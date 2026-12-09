#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "Camera.h"
#include "Shader.h"
#include "ShadowEntity.h"
#include "Door.h"
#include "Collectible.h"

namespace {
constexpr float tileSize = 3.0f;
constexpr float roomHeight = 3.0f;
constexpr float eyeHeight = 1.65f;
constexpr float playerRadius = 0.24f;
constexpr float storageOpeningWidth = 1.18f;
constexpr float storageOpeningHeight = 2.12f;

using Tile = std::pair<int, int>;

struct Placement {
    glm::vec2 center;
    float angle;
    glm::vec2 half;

    glm::vec2 toWorld(glm::vec2 local) const
    {
        const float c = std::cos(angle), s = std::sin(angle);
        return center + glm::vec2(c * local.x - s * local.y, s * local.x + c * local.y);
    }

    bool blocks(glm::vec2 point) const
    {
        const float c = std::cos(angle), s = std::sin(angle);
        const auto d = point - center;
        const glm::vec2 local(c * d.x + s * d.y, -s * d.x + c * d.y);
        const auto offset = glm::abs(local) - half;
        return glm::length(glm::max(offset, glm::vec2(0))) < playerRadius;
    }
};

struct Layout {
    std::set<Tile> tiles;
    int firstTurn = 0;
    int riseTile = -1; // X cell of the one-tile uphill section, after the branch.
    int zSign = 1;
    Tile junction;
    Tile mainEnd;
    Tile branchEnd;
    Tile handWall;
    Tile tallyWall;

    bool inHall(int x, int z) const
    {
        return std::abs(x - firstTurn) <= 1 && z * zSign >= 2 && z * zSign <= 4;
    }

    bool contains(int x, int z) const
    {
        return tiles.count({x, z}) != 0;
    }

    float floor(float x) const
    {
        const float rampStart = 2.0f * tileSize;
        const float rampEnd = (firstTurn - 1) * tileSize;
        float height = -1.8f * std::clamp((x - rampStart) / (rampEnd - rampStart), 0.0f, 1.0f);
        if (riseTile >= 0)
            height += 1.8f * std::clamp((x - riseTile * tileSize) / tileSize, 0.0f, 1.0f);
        return height;
    }

    std::vector<float> heightBreakpoints() const
    {
        std::vector<float> points{2.0f * tileSize, (firstTurn - 1) * tileSize};
        if (riseTile >= 0)
        {
            points.push_back(riseTile * tileSize);
            points.push_back((riseTile + 1) * tileSize);
        }
        return points;
    }

    int slopeDirection(int x) const
    {
        const float difference = floor((x + 1) * tileSize) - floor(x * tileSize);
        return difference > 0.0001f ? 1 : (difference < -0.0001f ? -1 : 0);
    }

    glm::vec2 storageDoor() const
    {
        return {(firstTurn + 0.5f - zSign) * tileSize,
                (4.5f * zSign + 0.5f) * tileSize};
    }

    Tile storageTile() const { return {firstTurn-zSign,5*zSign}; }
    Tile storageEntranceTile() const { return {firstTurn-zSign,4*zSign}; }

    static constexpr float storageCrateTop=1.16f;
    std::array<Placement,3> storageCrates() const
    {
        const auto room=storageTile();
        const glm::vec2 center((room.first+0.5f)*tileSize,(room.second+0.5f)*tileSize);
        const float sign=static_cast<float>(zSign);
        return {Placement{center+glm::vec2(0.78f*sign,0.99f*sign),0,{0.48f,0.40f}},
                Placement{center+glm::vec2(0.84f*sign,1.01f*sign),0,{0.38f,0.32f}},
                Placement{center+glm::vec2(0.04f*sign,1.12f*sign),0,{0.26f,0.28f}}};
    }

    bool connected(Tile a,Tile b) const
    {
        if(!contains(a.first,a.second)||!contains(b.first,b.second)) return false;
        if(std::abs(a.first-b.first)+std::abs(a.second-b.second)!=1) return false;
        if(a==storageTile()) return b==storageEntranceTile();
        if(b==storageTile()) return a==storageEntranceTile();
        return true;
    }

    bool storageWallOccludes(glm::vec3 from,glm::vec3 to) const
    {
        const auto tile=storageTile();
        if(!contains(tile.first,tile.second)) return false;
        const auto center=storageDoor();
        const float floorY=floor(center.x), left=center.x-storageOpeningWidth*0.5f;
        const float right=center.x+storageOpeningWidth*0.5f;
        return Door::rayBox(from,to,{tile.first*tileSize,floorY,center.y-0.001f},
                                  {left,floorY+roomHeight,center.y+0.001f}) ||
               Door::rayBox(from,to,{right,floorY,center.y-0.001f},
                                  {(tile.first+1)*tileSize,floorY+roomHeight,center.y+0.001f}) ||
               Door::rayBox(from,to,{left,floorY+storageOpeningHeight,center.y-0.001f},
                                  {right,floorY+roomHeight,center.y+0.001f});
    }

    glm::vec2 cartCenter() const
    {
        return {(firstTurn + 0.5f + zSign * 0.60f) * tileSize,
                (3.85f * zSign + 0.5f) * tileSize};
    }

    std::array<Placement, 4> fixtures() const
    {
        const float sign = static_cast<float>(zSign);
        const float center = (firstTurn + 0.5f) * tileSize;
        const float reverse = zSign > 0 ? 0.0f : 3.14159265f;
        const auto place = [&](float x, float row, float angle, glm::vec2 half) -> Placement {
            return {{center + x * sign, (row * sign + 0.5f) * tileSize}, reverse + angle, half};
        };

        auto cabinet = place(-3.99f, 3.45f, 0.0f, {0.41f, 0.43f});
        // Center the collision rectangle over the cabinet and its projecting drawer.
        cabinet.center = cabinet.toWorld({0.14f, 0.0f});
        return {cabinet, place(-2.36f, 2.68f, 0.62f, {0.23f, 0.21f}),
                place(3.76f, 2.72f, -0.15f, {0.34f, 0.25f}),
                place(3.55f, 3.04f, 0.28f, {0.25f, 0.21f})};
    }

    bool canStand(glm::vec2 position) const
    {
        const auto room=storageTile();
        if(contains(room.first,room.second))
            for(const auto& crate:storageCrates())
                if(crate.blocks(position)) return false;
        const auto cart = cartCenter();
        if (std::abs(position.x - cart.x) < 0.61f + playerRadius &&
            std::abs(position.y - cart.y) < 0.41f + playerRadius)
            return false;

        for (const auto& fixture : fixtures())
            if (fixture.blocks(position))
                return false;

        const int left = static_cast<int>(std::floor((position.x - playerRadius) / tileSize));
        const int right = static_cast<int>(std::floor((position.x + playerRadius) / tileSize));
        const int near = static_cast<int>(std::floor((position.y - playerRadius) / tileSize));
        const int far = static_cast<int>(std::floor((position.y + playerRadius) / tileSize));
        for (int x = left; x <= right; ++x)
            for (int z = near; z <= far; ++z)
            {
                if (!contains(x, z)) return false;
                if(x<right && !connected({x,z},{x+1,z})) return false;
                if(z<far && !connected({x,z},{x,z+1})) return false;
            }
        // The storage/hall connection is a door-width opening, not a missing wall.
        if(contains(storageTile().first,storageTile().second) &&
           std::abs(position.y-storageDoor().y)<playerRadius &&
           std::abs(position.x-storageDoor().x)+playerRadius>storageOpeningWidth*0.5f)
        {
            if(position.x+playerRadius>storageTile().first*tileSize &&
               position.x-playerRadius<(storageTile().first+1)*tileSize) return false;
        }
        return true;
    }
};

Layout generateLayout(unsigned int seed)
{
    std::mt19937 random(seed);
    std::uniform_int_distribution<int> length(5, 8);
    std::uniform_int_distribution<int> side(0, 1);
    Layout layout;
    layout.zSign = side(random) ? 1 : -1;
    Tile current{0, 0};
    layout.tiles.insert(current);
    const auto extend = [&](int dx, int dz, int count) {
        for (int i = 0; i < count; ++i)
        {
            current.first += dx;
            current.second += dz * layout.zSign;
            layout.tiles.insert(current);
        }
    };

    // Alternating axes keep separate runs from contacting each other.
    extend(1, 0, length(random));
    layout.firstTurn = current.first;
    const int firstVerticalLength = std::uniform_int_distribution<int>(8, 11)(random);
    const int branchOffset = std::uniform_int_distribution<int>(6, firstVerticalLength - 2)(random);
    layout.junction = {current.first, branchOffset * layout.zSign};
    extend(0, 1, firstVerticalLength);
    for (int z = 2; z <= 4; ++z)
        for (int x = layout.firstTurn - 1; x <= layout.firstTurn + 1; ++x)
            layout.tiles.emplace(x, z * layout.zSign);
    for (int i = 0; i < 2; ++i)
    {
        const int straightLength = length(random);
        if (i == 1)
            layout.riseTile = current.first + std::uniform_int_distribution<int>(1, straightLength - 2)(random);
        extend(1, 0, straightLength);
        extend(0, 1, length(random));
    }
    extend(1, 0, length(random));

    layout.mainEnd = current;
    current = layout.junction;
    extend(1, 0, std::uniform_int_distribution<int>(2, 4)(random));
    layout.branchEnd = current;
    layout.handWall = layout.branchEnd;
    for (int x = layout.junction.first + 1; x <= layout.branchEnd.first; ++x)
        if ((x + branchOffset) % 4 == 3)
            layout.handWall = {x, layout.junction.second};
    int tallyRow = branchOffset + 1;
    for (int row = 6; row <= firstVerticalLength; ++row)
        if ((layout.firstTurn + row) % 4 == 3)
            tallyRow = row;
    layout.tallyWall = {layout.firstTurn, tallyRow * layout.zSign};
    layout.tiles.insert(layout.storageTile()); // enclosed room behind the original STORES door
    return layout;
}

Door placeStorageDoor(const Layout& layout)
{
    Door door;
    door.width=storageOpeningWidth;
    door.height=storageOpeningHeight;
    door.thickness=0.08f;
    door.corridorWidth=1.30f; // keep the original narrow black frame
    door.corridorHeight=2.19f;
    const auto center=layout.storageDoor();
    const float sign=static_cast<float>(layout.zSign);
    door.position={center.x-sign*door.width*0.5f,layout.floor(center.x),center.y-0.025f*sign};
    door.baseRotationY=layout.zSign>0 ? 0.0f : 180.0f;
    door.openDirection=-1.0f; // swing inward into the storage room in either map orientation
    return door;
}

Collectible placeStorageCollectible(const Layout& layout)
{
    Collectible item;
    const auto room=layout.storageTile();
    const auto crate=layout.storageCrates()[0];
    const float x=crate.center.x;
    const float floor=layout.floor(x);
    // Rest the archive on the stacked crate; its lowest vertex is -0.045.
    item.position={x+0.08f*layout.zSign,floor+Layout::storageCrateTop+0.045f,
                   crate.center.y-0.08f*layout.zSign};
    item.rotationY=-14.0f*layout.zSign;
    item.triggerMin={room.first*tileSize+playerRadius,floor+0.2f,room.second*tileSize+playerRadius};
    item.triggerMax={(room.first+1)*tileSize-playerRadius,floor+roomHeight-0.2f,
                     (room.second+1)*tileSize-playerRadius};
    return item;
}

// Preset locations derived from this generated map's remote ends and bends.
std::vector<ShadowSpawn> placeShadowSpawns(const Layout& layout)
{
    std::vector<ShadowSpawn> points;
    const std::array<Tile, 4> directions{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    for (const auto& [x, z] : layout.tiles)
    {
        if (Tile{x,z}==layout.storageTile() || x < layout.firstTurn || layout.inHall(x, z) || std::abs(z) < 5) continue;
        std::vector<glm::vec2> open;
        for (const auto& [dx, dz] : directions)
            if (layout.contains(x + dx, z + dz)) open.push_back({dx, dz});
        const bool deadEnd = open.size() == 1;
        const bool corner = open.size() == 2 && glm::dot(open[0], open[1]) == 0.0f;
        if (!deadEnd && !corner) continue;
        glm::vec2 position((x + 0.5f) * tileSize, (z + 0.5f) * tileSize);
        if (deadEnd) position -= open[0] * 0.55f;
        if (!layout.canStand(position)) continue;
        points.push_back({{position.x, layout.floor(position.x), position.y},
                          std::atan2(open[0].x, open[0].y)});
    }
    std::sort(points.begin(), points.end(), [](const ShadowSpawn& a, const ShadowSpawn& b) {
        return glm::dot(a.feet, a.feet) < glm::dot(b.feet, b.feet);
    });
    return points;
}

// Supercover DDA: inspect every crossed XZ cell, including both sides of a vertex.
bool shadowLineOfSight(const Layout& layout, glm::vec3 from, glm::vec3 to, const Door* door = nullptr)
{
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(from[axis]) || !std::isfinite(to[axis])) return false;

    if (layout.storageWallOccludes(from,to) || (door && door->occludes(from,to))) return false;

    // y - floor(x) is piecewise linear. Check its endpoints and ramp breakpoints.
    const auto insideHeight = [&](double t) {
        const auto p = from + (to - from) * static_cast<float>(t);
        const float floor = layout.floor(p.x);
        return p.y > floor && p.y < floor + roomHeight;
    };
    if (!insideHeight(0.0) || !insideHeight(1.0)) return false;
    if (from.x != to.x)
        for (float x : layout.heightBreakpoints())
        {
            const double t = (double(x) - from.x) / (double(to.x) - from.x);
            if (t > 0.0 && t < 1.0 && !insideHeight(t)) return false;
        }

    const double x0 = double(from.x) / tileSize, z0 = double(from.z) / tileSize;
    const double dx = (double(to.x) - from.x) / tileSize;
    const double dz = (double(to.z) - from.z) / tileSize;
    int x = static_cast<int>(std::floor(x0)), z = static_cast<int>(std::floor(z0));
    const int endX = static_cast<int>(std::floor(double(to.x) / tileSize));
    const int endZ = static_cast<int>(std::floor(double(to.z) / tileSize));
    const int stepX = (dx > 0.0) - (dx < 0.0);
    const int stepZ = (dz > 0.0) - (dz < 0.0);
    const double infinity = std::numeric_limits<double>::infinity();
    const double deltaX = stepX ? std::abs(1.0 / dx) : infinity;
    const double deltaZ = stepZ ? std::abs(1.0 / dz) : infinity;
    double nextX = stepX ? ((stepX > 0 ? x + 1.0 : double(x)) - x0) / dx : infinity;
    double nextZ = stepZ ? ((stepZ > 0 ? z + 1.0 : double(z)) - z0) / dz : infinity;
    const bool alongXBoundary = stepX == 0 && x0 == std::floor(x0);
    const bool alongZBoundary = stepZ == 0 && z0 == std::floor(z0);
    const auto open = [&](int cellX, int cellZ) {
        if (!layout.contains(cellX, cellZ)) return false;
        // A ray on a wall plane must not see through the wall's edge.
        if (alongXBoundary && !layout.connected({cellX,cellZ},{cellX-1,cellZ})) return false;
        if (alongZBoundary && !layout.connected({cellX,cellZ},{cellX,cellZ-1})) return false;
        if (alongXBoundary && alongZBoundary && !layout.contains(cellX - 1, cellZ - 1)) return false;
        return true;
    };
    const int budget = std::abs(endX - x) + std::abs(endZ - z) + 3;
    for (int visited = 0; visited < budget; ++visited)
    {
        if (!open(x, z)) return false;
        if (x == endX && z == endZ) return true;
        if (stepX != 0 && stepZ != 0 && std::abs(nextX - nextZ) <= 1e-10)
        {
            if (!open(x + stepX, z) || !open(x, z + stepZ) ||
                !layout.connected({x,z},{x+stepX,z}) || !layout.connected({x,z},{x,z+stepZ}) ||
                !layout.connected({x+stepX,z},{x+stepX,z+stepZ}) ||
                !layout.connected({x,z+stepZ},{x+stepX,z+stepZ})) return false;
            x += stepX; z += stepZ;
            nextX += deltaX; nextZ += deltaZ;
        }
        else if (nextX < nextZ)
        {
            if(!layout.connected({x,z},{x+stepX,z})) return false;
            x += stepX; nextX += deltaX;
        }
        else
        {
            if(!layout.connected({x,z},{x,z+stepZ})) return false;
            z += stepZ; nextZ += deltaZ;
        }
    }
    return false;
}

struct Lamp {
    Tile tile;
    bool warm;
};

std::vector<Lamp> placeLamps(const Layout& layout)
{
    std::vector<Lamp> lamps;
    for (const auto& [x, z] : layout.tiles)
    {
        if (Tile{x,z}!=layout.storageTile() && !layout.inHall(x, z) && ((x + z * layout.zSign) % 4 == 1))
            lamps.push_back({{x, z}, false});
    }
    lamps.push_back({layout.storageTile(),false}); // independently switchable room lamp
    lamps.push_back({{layout.firstTurn, 4 * layout.zSign}, true});
    return lamps;
}


float inkSegment(glm::vec2 point, glm::vec2 from, glm::vec2 to, float width)
{
    const auto axis = to - from;
    const float t = std::clamp(glm::dot(point - from, axis) / glm::dot(axis, axis), 0.0f, 1.0f);
    const float distance = glm::length(point - from - axis * t);
    return 1.0f - glm::smoothstep(width * 0.65f, width * 1.25f, distance);
}

float graffitiInk(glm::vec2 p, int motif)
{
    const auto oval = [&](glm::vec2 center, glm::vec2 radii) {
        const float radius = glm::length((p - center) / radii);
        return 1.0f - glm::smoothstep(0.72f, 1.06f, radius);
    };
    float ink = 0.0f;
    const auto line = [&](glm::vec2 a, glm::vec2 b, float width) {
        ink = std::max(ink, inkSegment(p, a, b, width));
    };
    if (motif == 0)
    {
        ink = std::max(ink, oval({-0.48f, 0.46f}, {0.07f, 0.10f}) * 0.76f);
        ink = std::max(ink, oval({0.41f, -0.40f}, {0.09f, 0.065f}) * 0.73f);
        line({-0.29f, 0.29f}, {-0.44f, 0.48f}, 0.022f);
        line({0.23f, 0.34f}, {0.32f, 0.48f}, 0.019f);
    }
    else if (motif == 1)
    {
        line({-0.49f, 0.04f}, {-0.77f, 0.11f}, 0.024f);
        line({-0.46f, -0.12f}, {-0.72f, -0.24f}, 0.025f);
        line({0.43f, 0.04f}, {0.73f, 0.20f}, 0.025f);
        line({0.47f, -0.11f}, {0.80f, -0.12f}, 0.019f);
    }
    else
    {
        line({-0.56f, 0.03f}, {-0.70f, 0.65f}, 0.049f);
        line({-0.70f, 0.65f}, {-0.19f, 0.38f}, 0.041f);
        line({0.59f, -0.02f}, {0.67f, 0.72f}, 0.047f);
        line({0.67f, 0.72f}, {0.23f, 0.40f}, 0.044f);
        line({-0.23f, 0.47f}, {-0.035f, 0.37f}, 0.028f);
        line({-0.035f, 0.37f}, {0.17f, 0.49f}, 0.028f);
    }
    ink = std::max(ink, oval({-0.23f, 0.16f}, {0.10f, 0.17f}));
    ink = std::max(ink, oval({0.24f, 0.20f}, {0.068f, 0.12f}));
    line({-0.24f, 0.08f}, {-0.28f, -0.23f}, 0.021f);
    const float x = p.x + 0.008f;
    const float smile = std::abs(p.y - (-0.36f + (1.42f - 0.22f * motif) * x * x + 0.09f * x));
    const float grin = (1.0f - glm::smoothstep(0.026f, 0.085f, smile)) *
                       (1.0f - glm::smoothstep(0.43f, 0.51f, std::abs(x)));
    return std::max(ink, grin);
}

// Binary PGM stores ink opacity (0 = wall, 255 = opaque black ink).
GLuint uploadGraffitiTexture(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    std::string magic;
    int width = 0, height = 0, maximum = 0;
    std::vector<unsigned char> pixels;
    if (!input)
    {
        // Keep the existing procedural decals available until an image atlas is installed.
        constexpr int tilePixels = 256;
        width = tilePixels * 3;
        height = tilePixels;
        pixels.resize(width * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const int motif = x / tilePixels;
                const glm::vec2 uv((x % tilePixels + 0.5f) / tilePixels, (y + 0.5f) / tilePixels);
                glm::vec2 p = uv * 2.0f - 1.0f;
                // Gentle continuous pen variation instead of independent dark texel squares.
                const float dry = 0.94f + 0.06f * std::sin(uv.x * 19.0f + std::sin(uv.y * 23.0f));
                const glm::vec2 wobble(std::sin(p.y * 23.0f + motif), std::sin(p.x * 19.0f - motif));
                p += wobble * 0.023f;
                pixels[y * width + x] = static_cast<unsigned char>(255.0f * graffitiInk(p, motif) * dry);
            }
        std::cerr << "Graffiti atlas unavailable; using existing procedural decals.\n";
    }
    else
    {
        input >> magic >> width >> height >> maximum;
        if (!input || magic != "P5" || width <= 0 || height <= 0 ||
            width != height * 3 || width > 12288 || maximum != 255)
        {
            std::cerr << "Invalid graffiti atlas: " << path << '\n';
            return 0;
        }
        input.get();
        pixels.resize(static_cast<std::size_t>(width) * height);
        if (!input.read(reinterpret_cast<char*>(pixels.data()), pixels.size()))
        {
            std::cerr << "Incomplete graffiti atlas: " << path << '\n';
            return 0;
        }
        for (int y = 0; y < height / 2; ++y)
            std::swap_ranges(pixels.begin() + y * width, pixels.begin() + (y + 1) * width,
                             pixels.begin() + (height - 1 - y) * width);
    }

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return texture;
}

enum class WallTrace { None, Tallies, Handprint, Number, Figure, SealedDoor, RevisedNumber, Graffiti };

struct WallDetail {
    float seed;
    float age;
    WallTrace trace;
};

WallDetail wallDetail(const Layout& layout, Tile tile, int side, unsigned int seed)
{
    const auto [x, z] = tile;
    auto hash = static_cast<std::uint32_t>(seed)
        ^ (static_cast<std::uint32_t>(x) * 0x9e3779b9u)
        ^ (static_cast<std::uint32_t>(z) * 0x85ebca6bu)
        ^ (static_cast<std::uint32_t>(side + 1) * 0xc2b2ae35u);
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    const float noiseSeed = static_cast<float>(hash & 1023u) / 1024.0f;
    const bool hall = layout.inHall(x, z);
    const bool branch = z == layout.junction.second && x > layout.junction.first;
    const float age = hall ? 0.28f : (z == 0 ? 0.45f : (branch ? 0.90f : 0.64f));
    WallTrace trace = WallTrace::None;

    if (side == 1 && tile == layout.mainEnd)
        trace = WallTrace::Figure;
    else if (side == 1 && tile == layout.branchEnd)
        trace = WallTrace::SealedDoor;
    else if (tile == layout.handWall &&
             side == (layout.zSign > 0 ? 0 : 2))
        trace = WallTrace::Handprint;
    else if (tile == Tile{layout.firstTurn, 5 * layout.zSign} && side == 1)
        trace = WallTrace::Number;
    else if (tile == layout.tallyWall && side == 3)
        trace = WallTrace::Tallies;
    else if (tile == Tile{layout.firstTurn - layout.zSign, 4 * layout.zSign} &&
             side == (layout.zSign > 0 ? 2 : 0))
        trace = WallTrace::RevisedNumber;

    // Choose one wall past the hall; leave the existing tally marks their own face.
    int graffitiRow = (seed & 1u) ? 6 : 5;
    if (layout.tallyWall.second == graffitiRow * layout.zSign)
        graffitiRow = 5;
    if (side == 3 && tile == Tile{layout.firstTurn, graffitiRow * layout.zSign})
        trace = WallTrace::Graffiti;

    return {noiseSeed, age, trace};
}

struct Vertex {
    float x, y, z;
    float surface;
    glm::vec2 wallUV{};
    glm::vec3 wallInfo{};
};

// Frame vertices come first; leaf vertices rotate around local x=0 at the hinge.
std::vector<Vertex> generateDoorMesh(const Door& door, GLsizei& frameCount)
{
    std::vector<Vertex> mesh;
    const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,float material) {
        for(const auto& p : {a,b,c,a,c,d}) mesh.push_back({p.x,p.y,p.z,material});
    };
    const auto box=[&](glm::vec3 low,glm::vec3 high,float material) {
        const glm::vec3 a(low.x,low.y,low.z),b(high.x,low.y,low.z),c(high.x,high.y,low.z),d(low.x,high.y,low.z);
        const glm::vec3 e(low.x,low.y,high.z),f(high.x,low.y,high.z),g(high.x,high.y,high.z),h(low.x,high.y,high.z);
        quad(a,d,c,b,material);quad(e,f,g,h,material);quad(a,e,h,d,material);
        quad(b,c,g,f,material);quad(d,h,g,c,material);quad(a,b,f,e,material);
    };
    const float side=(door.corridorWidth-door.width)*0.5f;
    box({-side,0,-0.10f},{0,door.corridorHeight,0.10f},32);
    box({door.width,0,-0.10f},{door.width+side,door.corridorHeight,0.10f},32);
    box({0,door.height,-0.10f},{door.width,door.corridorHeight,0.10f},32);
    frameCount=static_cast<GLsizei>(mesh.size());
    box({0,0.02f,-door.thickness*0.5f},{door.width,door.height,door.thickness*0.5f},31);
    for(float face : {-1.0f,1.0f})
    {
        const float z=face*(door.thickness*0.5f+0.009f);
        box({door.width-0.26f,0.98f,z-0.025f},{door.width-0.08f,1.02f,z+0.025f},33);
    }
    // Pure-geometry hinge barrels, carried by the leaf.
    for(float y : {0.20f,0.98f,1.85f})
        box({-0.025f,y,-0.075f},{0.025f,y+0.14f,0.075f},33);
    return mesh;
}

std::vector<Vertex> generateCollectibleMesh()
{
    std::vector<Vertex> mesh;
    const auto box=[&](glm::vec3 low,glm::vec3 high,float material) {
        const glm::vec3 p[8]={{low.x,low.y,low.z},{high.x,low.y,low.z},
                              {high.x,high.y,low.z},{low.x,high.y,low.z},
                              {low.x,low.y,high.z},{high.x,low.y,high.z},
                              {high.x,high.y,high.z},{low.x,high.y,high.z}};
        const int triangles[36]={0,3,2,0,2,1,4,5,6,4,6,7,0,4,7,0,7,3,
                                 1,2,6,1,6,5,3,7,6,3,6,2,0,1,5,0,5,4};
        for(int index:triangles) {const auto v=p[index];mesh.push_back({v.x,v.y,v.z,material});}
    };
    box({-0.16f,-0.04f,-0.11f},{0.16f,0.04f,0.11f},35); // emissive archive folder
    box({-0.12f,0.04f,-0.07f},{0.09f,0.045f,0.07f},36); // paper label
    box({0.11f,-0.045f,-0.115f},{0.135f,0.05f,0.115f},36); // fastening band
    return mesh;
}

std::vector<Vertex> generateMesh(const Layout& layout, const std::vector<Lamp>& lamps, unsigned int seed)
{
    std::vector<Vertex> mesh;
    const auto quad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, float surface) {
        for (auto point : {a, b, c, a, c, d})
            mesh.push_back({point.x, point.y, point.z, surface});
    };

    for (const auto& [x, z] : layout.tiles)
    {
        const float x0 = x * tileSize, x1 = x0 + tileSize;
        const float z0 = z * tileSize, z1 = z0 + tileSize;
        const glm::vec3 a(x0, layout.floor(x0), z0), b(x1, layout.floor(x1), z0);
        const glm::vec3 c(x1, layout.floor(x1), z1), d(x0, layout.floor(x0), z1);
        const glm::vec3 up(0.0f, roomHeight, 0.0f);
        quad(a, b, c, d, 0.0f);
        quad(a + up, b + up, c + up, d + up, 1.0f);
        const Tile tile{x, z};
        const auto wall = [&](int side, glm::vec3 start, glm::vec3 end) {
            const auto detail = wallDetail(layout, tile, side, seed);
            const glm::vec3 info(detail.seed, detail.age, static_cast<float>(detail.trace));
            const auto vertex = [&](glm::vec3 point, float u, float v) {
                return Vertex{point.x, point.y, point.z, 2.0f, {u, v}, info};
            };
            const auto lowerLeft = vertex(start, 0.0f, 0.0f);
            const auto lowerRight = vertex(end, tileSize, 0.0f);
            const auto upperRight = vertex(end + up, tileSize, roomHeight);
            const auto upperLeft = vertex(start + up, 0.0f, roomHeight);
            mesh.insert(mesh.end(), {lowerLeft, lowerRight, upperRight, lowerLeft, upperRight, upperLeft});
        };
        const auto needsWall=[&](Tile other) {
            return !layout.contains(other.first,other.second) ||
                   (!layout.connected(tile,other) && tile<other);
        };
        if (needsWall({x,z-1})) wall(0, a, b);
        if (needsWall({x+1,z})) wall(1, b, c);
        if (needsWall({x,z+1})) wall(2, c, d);
        if (needsWall({x-1,z})) wall(3, d, a);

        const auto lamp = std::find_if(lamps.begin(), lamps.end(),
                                       [tile](const Lamp& item) { return item.tile == tile; });
        if (lamp != lamps.end())
        {
            const float cx = x0 + tileSize / 2, cz = z0 + tileSize / 2;
            const float left = cx - 0.76f, right = cx + 0.76f;
            const float yl = layout.floor(left) + roomHeight - 0.045f;
            const float yr = layout.floor(right) + roomHeight - 0.045f;
            quad({left, yl, cz - 0.25f}, {right, yr, cz - 0.25f},
                 {right, yr, cz + 0.25f}, {left, yl, cz + 0.25f}, 5.0f);
            constexpr float inset = 0.06f;
            quad({left + inset, yl - 0.015f, cz - 0.18f}, {right - inset, yr - 0.015f, cz - 0.18f},
                 {right - inset, yr - 0.015f, cz + 0.18f}, {left + inset, yl - 0.015f, cz + 0.18f},
                 lamp->warm ? 4.0f : 3.0f);
        }
    }
    const auto box = [&](glm::vec3 a, glm::vec3 b, float surface) {
        const glm::vec3 p(a.x, a.y, b.z), q(b.x, a.y, a.z), r(b.x, a.y, b.z);
        const glm::vec3 s(a.x, b.y, a.z), t(a.x, b.y, b.z), u(b.x, b.y, a.z);
        quad(a, q, r, p, surface);
        quad(s, t, b, u, surface);
        quad(a, s, u, q, surface);
        quad(p, r, b, t, surface);
        quad(a, p, t, s, surface);
        quad(q, u, b, r, surface);
    };
    const float hallCenter = (layout.firstTurn + 0.5f) * tileSize;
    const float hallFloor = layout.floor(hallCenter);
    const float towardExit = static_cast<float>(layout.zSign);
    const float backWall = (4.5f * towardExit + 0.5f) * tileSize;
    const auto panel = [&](float x0, float y0, float x1, float y1, float z, float surface) {
        quad({x0, hallFloor + y0, z}, {x1, hallFloor + y0, z},
             {x1, hallFloor + y1, z}, {x0, hallFloor + y1, z}, surface);
    };
    const float storage = layout.storageDoor().x;
    const float doorFace = layout.storageDoor().y - 0.025f * towardExit;
    // Replace the old baked door/handle with a real aperture and the dynamic leaf.
    // Restore wallpaper on both sides and above the original 1.30 x 2.19 m frame.
    const auto room=layout.storageTile();
    const float portalZ=layout.storageDoor().y;
    panel(room.first*tileSize,0,storage-0.65f,roomHeight,portalZ,2.0f);
    panel(storage+0.65f,0,(room.first+1)*tileSize,roomHeight,portalZ,2.0f);
    panel(storage-0.65f,2.19f,storage+0.65f,roomHeight,portalZ,2.0f);

    // Draw lettering and arrows as geometric pixels on the sign face.
    const auto sign = [&](const char* label, float center, float height, float z,
                          float face, bool downArrow) {
        constexpr float pixel = 0.021f;
        const float startX = center + towardExit * 0.43f;
        panel(center - 0.51f, height - 0.025f, center + 0.51f, height + 0.13f, z, face);
        const auto glyph = [&](char letter) -> const char* {
            switch (letter)
            {
                case 'E': return "111100110100111";
                case 'X': return "101101010101101";
                case 'I': return "111010010010111";
                case 'T': return "111010010010010";
                case 'S': return "111100111001111";
                case 'O': return "111101101101111";
                case 'R': return "110101110101101";
                default: return "000000000000000";
            }
        };
        int offset = 0;
        const float inkZ = z - 0.003f * towardExit;
        const auto mark = [&](int column, int row) {
            const float x = startX - towardExit * column * pixel;
            const float y = height + (4 - row) * pixel;
            const float other = x - towardExit * pixel;
            panel(std::min(x, other), y, std::max(x, other), y + pixel, inkZ, 12.0f);
        };
        while (*label)
        {
            const char* grid = glyph(*label++);
            for (int row = 0; row < 5; ++row)
                for (int column = 0; column < 3; ++column)
                    if (grid[row * 3 + column] == '1')
                        mark(offset + column, row);
            offset += 4;
        }
        const char* arrow = "0010001110101010010000100";
        for (int row = 0; row < 5; ++row)
            for (int column = 0; column < 5; ++column)
                if (arrow[row * 5 + column] == '1')
                    mark(36 + column, downArrow ? 4 - row : row);
    };
    sign("STORES", storage, 2.3f, doorFace - 0.012f * towardExit, 10.0f, true);
    sign("EXIT", hallCenter, 2.57f, backWall - 0.13f * towardExit, 11.0f, false);

    const auto cart = layout.cartCenter();
    const float cartWidth = 0.61f, cartDepth = 0.41f;
    const auto cartBox = [&](float left, float low, float near, float right, float high,
                             float far, float surface) {
        box({cart.x + left, hallFloor + low, cart.y + near},
            {cart.x + right, hallFloor + high, cart.y + far}, surface);
    };
    for (float level : {0.24f, 0.70f})
    {
        cartBox(-cartWidth, level, -cartDepth, cartWidth, level + 0.04f, cartDepth, 14.0f);
        for (float side : {-1.0f, 1.0f})
        {
            const float x = side * (cartWidth - 0.021f);
            const float z = side * (cartDepth - 0.021f);
            cartBox(x - 0.02f, level + 0.04f, -cartDepth,
                    x + 0.02f, level + 0.096f, cartDepth, 13.0f);
            cartBox(-cartWidth, level + 0.04f, z - 0.02f,
                    cartWidth, level + 0.096f, z + 0.02f, 13.0f);
        }
    }
    for (float x : {-0.53f, 0.53f})
        for (float z : {-0.33f, 0.33f})
        {
            cartBox(x - 0.026f, 0.13f, z - 0.026f, x + 0.026f, 0.73f, z + 0.026f, 13.0f);
            constexpr int wheelSides = 16;
            for (int i = 0; i < wheelSides; ++i)
            {
                const float a = i * 6.2831853f / wheelSides;
                const float b = (i + 1) * 6.2831853f / wheelSides;
                const glm::vec3 center(cart.x + x, hallFloor + 0.105f, cart.y + z);
                const glm::vec3 p = center + glm::vec3(0.105f * std::cos(a), 0.105f * std::sin(a), 0);
                const glm::vec3 q = center + glm::vec3(0.105f * std::cos(b), 0.105f * std::sin(b), 0);
                const glm::vec3 tread(0, 0, 0.054f);
                quad(p - tread, q - tread, q + tread, p + tread, 8.0f);
                quad(center - tread, p - tread, q - tread, center - tread, 8.0f);
                quad(center + tread, p + tread, q + tread, center + tread, 8.0f);
            }
        }
    const float handleX = 0.53f * towardExit;
    for (float z : {-0.34f, 0.34f})
        cartBox(handleX - 0.024f, 0.74f, z - 0.024f, handleX + 0.024f,
                0.98f, z + 0.024f, 13.0f);
    cartBox(handleX - 0.025f, 0.955f, -0.36f, handleX + 0.025f, 1.0f, 0.36f, 13.0f);

    const auto paint = [&](float x0, float z0, float x1, float z1) {
        const float y = hallFloor + 0.008f;
        quad({x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, 15.0f);
    };
    for (int bay = 0; bay < 3; ++bay)
    {
        const float z = cart.y - 1.75f * towardExit * bay;
        for (float x : {cart.x - 0.83f, cart.x + 0.83f})
            for (float end : {-0.58f, 0.58f})
            {
                const float cornerZ = z + end;
                const float innerX = x + (cart.x > x ? 0.29f : -0.29f);
                const float innerZ = cornerZ + (z > cornerZ ? 0.31f : -0.31f);
                paint(std::min(x, innerX), cornerZ, std::max(x, innerX), cornerZ + 0.035f);
                paint(x, std::min(cornerZ, innerZ), x + 0.035f, std::max(cornerZ, innerZ));
            }
    }
    const float trackHeight = hallFloor + 0.009f;
    const auto print = [&](float x, float z, float width, float length) {
        constexpr int sides = 12;
        const glm::vec3 center(x, trackHeight, z);
        for (int i = 0; i < sides; ++i)
        {
            const float a = i * 6.2831853f / sides;
            const float b = (i + 1) * 6.2831853f / sides;
            const glm::vec3 left = center + glm::vec3(width * std::cos(a), 0, length * std::sin(a));
            const glm::vec3 right = center + glm::vec3(width * std::cos(b), 0, length * std::sin(b));
            quad(center, left, right, center, 19.0f);
        }
    };
    for (int step = 0; step < 5; ++step)
    {
        const float x = storage + 0.16f * towardExit * step + (step % 2 ? 0.10f : -0.10f);
        const float z = backWall - (0.39f + 0.50f * step) * towardExit;
        print(x, z, 0.048f, 0.075f);
        print(x, z + 0.102f * towardExit, 0.037f, 0.039f);
    }

    const auto fixtureBox = [&](const Placement& item, glm::vec3 a, glm::vec3 b, float surface) {
        const auto point = [&](float x, float y, float z) {
            const auto p = item.toWorld({x, z});
            return glm::vec3(p.x, hallFloor + y, p.y);
        };
        const auto p = point(a.x, a.y, a.z), q = point(b.x, a.y, a.z);
        const auto r = point(b.x, a.y, b.z), t = point(a.x, a.y, b.z);
        const auto u = point(a.x, b.y, a.z), v = point(b.x, b.y, a.z);
        const auto w = point(b.x, b.y, b.z), n = point(a.x, b.y, b.z);
        quad(p, q, r, t, surface);
        quad(u, n, w, v, surface);
        quad(p, u, v, q, surface);
        quad(t, r, w, n, surface);
        quad(p, t, n, u, surface);
        quad(q, v, w, r, surface);
    };

    const Placement wall{{hallCenter - 4.48f * towardExit,
                          (3.58f * towardExit + 0.5f) * tileSize},
                         towardExit > 0.0f ? 0.0f : 3.14159265f, {}};
    const auto wallPoint = [&](float u, float y, float depth) {
        const auto p = wall.toWorld({depth, -u});
        return glm::vec3(p.x, hallFloor + y, p.y);
    };
    const auto wallQuad = [&](float u, float y, float width, float height, float depth, float surface) {
        quad(wallPoint(u, y, depth), wallPoint(u + width, y, depth),
             wallPoint(u + width, y + height, depth), wallPoint(u, y + height, depth), surface);
    };

    constexpr float clockU = -0.94f;
    constexpr float clockY = 2.12f;
    const auto clockDisk = [&](float radius, float depth, float surface) {
        for (int i = 0; i < 36; ++i)
        {
            const float a = i * 6.2831853f / 36.0f;
            const float b = (i + 1) * 6.2831853f / 36.0f;
            const auto center = wallPoint(clockU, clockY, depth);
            quad(center, wallPoint(clockU + radius * std::cos(a), clockY + radius * std::sin(a), depth),
                 wallPoint(clockU + radius * std::cos(b), clockY + radius * std::sin(b), depth),
                 center, surface);
        }
    };
    clockDisk(0.218f, 0.035f, 20.0f);
    clockDisk(0.197f, 0.040f, 21.0f);
    const auto clockMark = [&](float angle, float from, float to, float width) {
        const float du = std::sin(angle), dy = std::cos(angle);
        const auto point = [&](float radius, float across) {
            return wallPoint(clockU + radius * du + across * dy,
                             clockY + radius * dy - across * du, 0.043f);
        };
        quad(point(from, -width), point(to, -width), point(to, width), point(from, width), 22.0f);
    };
    for (int hour = 0; hour < 12; ++hour)
        clockMark(hour * 6.2831853f / 12.0f, 0.157f, 0.177f, 0.005f);
    clockMark(12.0f * 6.2831853f / 60.0f, -0.018f, 0.145f, 0.005f);
    clockMark(9.2f * 6.2831853f / 12.0f, -0.018f, 0.100f, 0.008f);

    // Paper log, ruled entries, and a last unchecked row.
    fixtureBox(wall, {0.002f, 1.30f, -0.44f}, {0.045f, 1.99f, 0.46f}, 20.0f);
    wallQuad(-0.395f, 1.35f, 0.80f, 0.60f, 0.048f, 25.0f);
    wallQuad(-0.388f, 1.36f, 0.78f, 0.58f, 0.049f, 21.0f);
    wallQuad(0.37f, 1.36f, 0.023f, 0.055f, 0.051f, 25.0f);
    constexpr const char* logLetters[] = {"100100100100111", "111101101101111", "111100101101111"};
    for (int letter = 0; letter < 3; ++letter)
        for (int row = 0; row < 5; ++row)
            for (int col = 0; col < 3; ++col)
                if (logLetters[letter][row * 3 + col] == '1')
                    wallQuad(-0.34f + (letter * 4 + col) * 0.013f, 1.91f - row * 0.013f,
                             0.013f, 0.013f, 0.052f, 22.0f);
    for (int row = 0; row < 6; ++row)
    {
        const float y = 1.43f + row * 0.066f;
        wallQuad(-0.35f, y, 0.68f, 0.003f, 0.051f, 23.0f);
        if (row > 0)
        {
            wallQuad(-0.28f, y + 0.018f, 0.13f + row % 3 * 0.025f, 0.008f, 0.052f, 22.0f);
            wallQuad(0.09f, y + 0.018f, 0.10f, 0.008f, 0.052f, 22.0f);
        }
    }
    for (float u : {-0.31f, -0.05f, 0.15f, 0.31f})
        wallQuad(u, 1.43f, 0.003f, 0.33f, 0.051f, 23.0f);
    wallQuad(-0.065f, 1.92f, 0.16f, 0.035f, 0.054f, 24.0f);
    wallQuad(0.27f, 1.36f, 0.13f, 0.12f, 0.053f, 25.0f);

    const auto fixtures = layout.fixtures();
    auto cabinet = fixtures[0];
    cabinet.center = cabinet.toWorld({-0.14f, 0.0f});
    fixtureBox(cabinet, {-0.27f, 0.0f, -0.43f}, {0.27f, 0.75f, 0.43f}, 24.0f);
    for (float y : {0.12f, 0.31f})
    {
        fixtureBox(cabinet, {0.271f, y, -0.40f}, {0.285f, y + 0.16f, 0.40f}, 26.0f);
        fixtureBox(cabinet, {0.285f, y + 0.06f, -0.075f}, {0.311f, y + 0.08f, 0.075f}, 22.0f);
    }
    fixtureBox(cabinet, {0.271f, 0.51f, -0.40f}, {0.278f, 0.70f, 0.40f}, 22.0f);
    fixtureBox(cabinet, {0.275f, 0.515f, -0.36f}, {0.49f, 0.546f, 0.36f}, 26.0f);
    for (float z : {-0.36f, 0.32f})
        fixtureBox(cabinet, {0.28f, 0.546f, z}, {0.49f, 0.625f, z + 0.04f}, 26.0f);
    fixtureBox(cabinet, {0.49f, 0.51f, -0.40f}, {0.52f, 0.66f, 0.40f}, 24.0f);
    fixtureBox(cabinet, {0.52f, 0.57f, -0.075f}, {0.55f, 0.59f, 0.075f}, 22.0f);
    fixtureBox(cabinet, {0.30f, 0.546f, -0.16f}, {0.44f, 0.557f, 0.03f}, 21.0f);
    Placement clipboard = cabinet;
    clipboard.center = cabinet.toWorld({0.08f, 0.09f});
    clipboard.angle += 0.31f;
    fixtureBox(clipboard, {-0.13f, 0.75f, -0.17f}, {0.13f, 0.77f, 0.17f}, 20.0f);
    fixtureBox(clipboard, {-0.107f, 0.77f, -0.145f}, {0.107f, 0.775f, 0.14f}, 21.0f);

    const auto& chair = fixtures[1];
    for (float x : {-0.18f, 0.18f})
        for (float z : {-0.18f, 0.18f})
            fixtureBox(chair, {x - 0.019f, 0.0f, z - 0.019f}, {x + 0.019f, 0.44f, z + 0.019f}, 24.0f);
    fixtureBox(chair, {-0.225f, 0.43f, -0.21f}, {0.225f, 0.47f, 0.21f}, 20.0f);
    for (float x : {-0.18f, 0.18f})
        fixtureBox(chair, {x - 0.018f, 0.44f, 0.16f}, {x + 0.018f, 0.88f, 0.20f}, 24.0f);
    fixtureBox(chair, {-0.23f, 0.72f, 0.16f}, {0.23f, 0.89f, 0.20f}, 20.0f);
    for (std::size_t i = 2; i < fixtures.size(); ++i)
    {
        const auto& item = fixtures[i];
        const float height = i == 2 ? 0.32f : 0.22f;
        const auto half = item.half;
        fixtureBox(item, {-half.x, 0, -half.y}, {half.x, height - 0.035f, half.y}, 27.0f);
        fixtureBox(item, {-half.x, height - 0.035f, -half.y}, {half.x, height, half.y}, 20.0f);
        fixtureBox(item, {-half.x - 0.004f, height * 0.36f, -0.09f},
                   {-half.x, height * 0.56f, 0.09f}, 25.0f);
        fixtureBox(item, {-half.x - 0.022f, height * 0.68f, -0.09f},
                   {-half.x, height * 0.78f, 0.09f}, 22.0f);
        if (i == 2)
        {
            auto meter = item;
            meter.center = item.toWorld({0.02f, -0.04f});
            meter.angle += 0.39f;
            fixtureBox(meter, {-0.10f, height, -0.068f}, {0.10f, height + 0.032f, 0.068f}, 23.0f);
            fixtureBox(meter, {-0.077f, height + 0.032f, -0.044f},
                       {-0.017f, height + 0.034f, 0.044f}, 24.0f);
            fixtureBox(meter, {0.020f, height + 0.032f, -0.025f},
                       {0.053f, height + 0.038f, 0.025f}, 22.0f);
        }
    }
    // Reuse the scene's cube/box primitive: no external geometry or textures.
    const auto crates=layout.storageCrates();
    const float crateFloor=layout.floor(crates[0].center.x);
    for(std::size_t i=0;i<crates.size();++i)
    {
        const auto& crate=crates[i];
        const float bottom=i==1 ? 0.70f : 0.0f;
        const float top=i==0 ? 0.70f : (i==1 ? Layout::storageCrateTop : 0.50f);
        const float hx=crate.half.x,hz=crate.half.y;
        const glm::vec3 origin(crate.center.x,crateFloor,crate.center.y);
        const auto part=[&](glm::vec3 low,glm::vec3 high,float material) {
            box(origin+low,origin+high,material);
        };
        part({-hx,bottom,-hz},{hx,top,hz},20);
        // Inset dark seams and timber braces on both exposed faces.
        for(float z:{-hz,hz})
        {
            for(int slat=1;slat<4;++slat)
            {
                const float y=bottom+(top-bottom)*slat/4.0f;
                part({-hx,y-0.004f,z-0.002f},{hx,y+0.004f,z+0.002f},22);
            }
            for(float x:{-hx+0.065f,hx-0.065f})
                part({x-0.032f,bottom+0.015f,z-0.006f},
                     {x+0.032f,top-0.015f,z+0.006f},27);
        }
        // Thin metal corner straps terminate at the same top as the wooden lid.
        for(float x:{-hx,hx})
            for(float z:{-hz+0.07f,hz-0.07f})
                part({x-0.004f,bottom,z-0.018f},{x+0.004f,top,z+0.018f},22);
    }
    return mesh;
}

void moveCamera(GLFWwindow* window, Camera& camera, const Layout& layout, float seconds, const Door* door = nullptr)
{
    const glm::vec2 forward = glm::normalize(glm::vec2(camera.Front.x, camera.Front.z));
    const glm::vec2 right(camera.Right.x, camera.Right.z);
    const auto down = [&](int key) { return glfwGetKey(window, key) == GLFW_PRESS ? 1.0f : 0.0f; };
    const glm::vec2 direction = forward * (down(GLFW_KEY_W) - down(GLFW_KEY_S))
                               + right * (down(GLFW_KEY_D) - down(GLFW_KEY_A));
    if (glm::length(direction) == 0.0f)
        return;

    const auto step = glm::normalize(direction) * camera.MovementSpeed * std::min(seconds, 0.05f);
    glm::vec2 position(camera.Position.x, camera.Position.z);
    const auto canMove=[&](glm::vec2 candidate) {
        return layout.canStand(candidate) && (!door || !door->blocks(candidate,playerRadius));
    };
    if (canMove(position + glm::vec2(step.x, 0))) position.x += step.x;
    if (canMove(position + glm::vec2(0, step.y))) position.y += step.y;
    camera.Position = {position.x, layout.floor(position.x) + eyeHeight, position.y};
}

void drawMinimap(const Layout& layout, const Camera& camera, int width, int height)
{
    int maxX = 0, minZ = 0, maxZ = 0;
    for (const auto& [x, z] : layout.tiles)
    {
        maxX = std::max(maxX, x);
        minZ = std::min(minZ, z);
        maxZ = std::max(maxZ, z);
    }
    constexpr int margin = 8;
    const int cols = maxX + 1, rows = maxZ - minZ + 1;
    const int scale = std::min({6, (width - 4 * margin) / cols, (height - 4 * margin) / rows});
    if (scale < 2)
        return;
    const int originX = width - cols * scale - 2 * margin;
    const int originY = height - rows * scale - 2 * margin;
    const auto box = [](int x, int y, int w, int h, float r, float g, float b) {
        glScissor(x, y, w, h);
        glClearColor(r, g, b, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    };
    glEnable(GL_SCISSOR_TEST);
    box(originX - margin, originY - margin, cols * scale + 2 * margin,
        rows * scale + 2 * margin, 0.08f, 0.09f, 0.1f);
    for (const auto& [x, z] : layout.tiles)
    {
        const int slope = layout.slopeDirection(x);
        const glm::vec3 tint = slope < 0 ? glm::vec3(0.65f, 0.48f, 0.13f) :
                               slope > 0 ? glm::vec3(0.88f, 0.38f, 0.10f) :
                                           glm::vec3(0.26f, 0.29f, 0.32f);
        box(originX + x * scale, originY + (maxZ - z) * scale, scale, scale, tint.r, tint.g, tint.b);
    }
    for(const auto& [x,z]:layout.tiles)
    {
        if(layout.contains(x+1,z) && !layout.connected({x,z},{x+1,z}))
            box(originX+(x+1)*scale-1,originY+(maxZ-z)*scale,1,scale,0.08f,0.09f,0.10f);
        if(layout.contains(x,z+1) && !layout.connected({x,z},{x,z+1}))
            box(originX+x*scale,originY+(maxZ-z)*scale,scale,1,0.08f,0.09f,0.10f);
    }
    const int playerX = originX + static_cast<int>(camera.Position.x * scale / tileSize);
    const int playerY = originY + static_cast<int>((maxZ + 1 - camera.Position.z / tileSize) * scale);
    box(playerX - 2, playerY - 2, 5, 5, 0.20f, 0.90f, 1.0f);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.15f, 0.14f, 0.10f, 1.0f);
}
}

int main(int, char** argv)
{
    glfwSetErrorCallback([](int, const char* message) {
        std::cerr << "GLFW: " << message << '\n';
    });
    if (!glfwInit())
        return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    GLFWwindow* window = glfwCreateWindow(1000, 720, "Campus After Hours", nullptr, nullptr);
    if (!window)
    {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
    {
        std::cerr << "Failed to initialize GLAD\n";
        glfwTerminate();
        return 1;
    }

    const auto shaderDir = std::filesystem::absolute(argv[0]).parent_path() / "shaders";
    Shader shader(shaderDir / "layout.vert", shaderDir / "layout.frag");
    GLint linked = GL_FALSE;
    glGetProgramiv(shader.ID, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        glfwTerminate();
        return 1;
    }

    const unsigned int seed = std::random_device{}();
    const auto layout = generateLayout(seed);
    const auto lamps = placeLamps(layout);
    const auto mesh = generateMesh(layout, lamps, seed);
    ShadowEntity shadow(placeShadowSpawns(layout), seed ^ 0x51ad09u);
    Door storageDoorEntity=placeStorageDoor(layout);
    Collectible collectible=placeStorageCollectible(layout);
    Camera camera({tileSize / 2, eyeHeight, tileSize / 2}, {0, 1, 0}, 0.0f);
    struct MouseState {
        Camera& camera;
        ShadowEntity& shadow;
        bool inputInterrupted = true;
        double x = 0, y = 0;
        bool first = true;
    } mouse{camera, shadow};

    glfwSetWindowUserPointer(window, &mouse);
    glfwSetCursorPosCallback(window, [](GLFWwindow* handle, double x, double y) {
        auto& state = *static_cast<MouseState*>(glfwGetWindowUserPointer(handle));
        if (!state.first)
            state.camera.ProcessMouseMovement(static_cast<float>(x - state.x), static_cast<float>(state.y - y));
        state.x = x;
        state.y = y;
        state.first = false;
    });
    glfwSetWindowFocusCallback(window, [](GLFWwindow* handle, int) {
        auto& state = *static_cast<MouseState*>(glfwGetWindowUserPointer(handle));
        state.first = true;
        state.inputInterrupted = true;
        state.shadow.resetStareTimer();
    });
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    GLuint array, buffer;
    glGenVertexArrays(1, &array);
    glGenBuffers(1, &buffer);
    glBindVertexArray(array);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, mesh.size() * sizeof(Vertex), mesh.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, surface)));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, wallUV)));
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, wallInfo)));
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    // Independent, immutable GPU geometry for the procedural shadow.
    const auto shadowVertices = buildShadowGeometry();
    GLuint shadowVAO = 0, shadowVBO = 0;
    glGenVertexArrays(1, &shadowVAO);
    glGenBuffers(1, &shadowVBO);
    glBindVertexArray(shadowVAO);
    glBindBuffer(GL_ARRAY_BUFFER, shadowVBO);
    glBufferData(GL_ARRAY_BUFFER, shadowVertices.size() * sizeof(glm::vec3),
                 shadowVertices.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glEnableVertexAttribArray(0);
    // Attributes 1..3 stay disabled; surface type is supplied before drawing.
    glBindVertexArray(array);
    GLsizei doorFrameCount=0;
    const auto doorVertices=generateDoorMesh(storageDoorEntity,doorFrameCount);
    GLuint doorVAO=0,doorVBO=0;
    glGenVertexArrays(1,&doorVAO);
    glGenBuffers(1,&doorVBO);
    glBindVertexArray(doorVAO);
    glBindBuffer(GL_ARRAY_BUFFER,doorVBO);
    glBufferData(GL_ARRAY_BUFFER,doorVertices.size()*sizeof(Vertex),doorVertices.data(),GL_STATIC_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glVertexAttribPointer(1,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,surface)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(array);
    const auto collectibleVertices=generateCollectibleMesh();
    GLuint collectibleVAO=0,collectibleVBO=0;
    glGenVertexArrays(1,&collectibleVAO);
    glGenBuffers(1,&collectibleVBO);
    glBindVertexArray(collectibleVAO);
    glBindBuffer(GL_ARRAY_BUFFER,collectibleVBO);
    glBufferData(GL_ARRAY_BUFFER,collectibleVertices.size()*sizeof(Vertex),collectibleVertices.data(),GL_STATIC_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glVertexAttribPointer(1,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,surface)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(array);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.15f, 0.14f, 0.10f, 1.0f);
    glfwSwapInterval(1);
    shader.use();
    const GLuint graffitiTexture = uploadGraffitiTexture(shaderDir.parent_path() / "assets" / "graffiti-atlas.pgm");
    if (!graffitiTexture)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    shader.setInt("uGraffitiTex", 1);
    shader.setInt("lampCount", static_cast<int>(lamps.size()));
    shader.setInt("storageLampIndex",static_cast<int>(lamps.size())-2);
    const auto storageTile=layout.storageTile();
    shader.setVec4("storageBounds",storageTile.first*tileSize,storageTile.second*tileSize,
                   (storageTile.first+1)*tileSize,(storageTile.second+1)*tileSize);
    shader.setVec2("storageDoor", layout.storageDoor());
    shader.setVec2("rampBounds", 2.0f * tileSize, (layout.firstTurn - 1) * tileSize);
    shader.setVec2("riseBounds", layout.riseTile * tileSize, (layout.riseTile + 1) * tileSize);
    for (std::size_t i = 0; i < lamps.size(); ++i)
    {
        const auto& [x, z] = lamps[i].tile;
        const float lightX = (x + 0.5f) * tileSize;
        shader.setVec3("lamps[" + std::to_string(i) + "]", lightX,
                       layout.floor(lightX) + roomHeight - 0.18f, (z + 0.5f) * tileSize);
    }

    double passedHallAt = -1.0, nearDoorAt = -1.0;
    double previousTime = glfwGetTime(), titleUpdated = previousTime;
    int frameCount = 0;
    bool ePressedLastFrame=false;
    bool titleDirty=false;
    std::cout << "Layout seed " << seed << ", " << layout.tiles.size() << " tiles" << std::endl;
    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
            break;
        const double now = glfwGetTime();
        const float dt = static_cast<float>(now - previousTime);
        previousTime = now; // Always advance the clock, including paused frames.
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        const bool focused = glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        const bool minimized = glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0 || width == 0 || height == 0;
        const bool interactive = focused && !minimized && !mouse.inputInterrupted &&
                                 std::isfinite(dt) && dt >= 0.0f && dt <= 0.1f;
        storageDoorEntity.update(dt,{camera.Position.x,camera.Position.z},playerRadius,interactive);
        const bool ePressed=glfwGetKey(window,GLFW_KEY_E)==GLFW_PRESS;
        collectible.updateEntry(camera.Position,interactive);
        if(interactive && ePressed && !ePressedLastFrame)
        {
            // One press has one action: archive interaction takes priority over the door.
            if(collectible.tryInteract(camera.Position,storageDoorEntity,
                                     shadowLineOfSight(layout,camera.Position,collectible.position,&storageDoorEntity)))
                titleDirty=true;
            else if(storageDoorEntity.canInteract(camera.Position))
            {
                storageDoorEntity.toggle();
                titleDirty=true;
            }
        }
        ePressedLastFrame=ePressed; // Also track held keys while unfocused.
        if (interactive) moveCamera(window, camera, layout, dt, &storageDoorEntity);
        collectible.updateEntry(camera.Position,interactive);
        shadow.update(camera.Position, camera.Front, dt,
                      [&](glm::vec3 a, glm::vec3 b) { return shadowLineOfSight(layout, a, b, &storageDoorEntity); },
                      interactive);
        mouse.inputInterrupted = false;
        if (width == 0 || height == 0)
        {
            glfwWaitEventsTimeout(0.1);
            continue;
        }

        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const auto projection = glm::perspective(glm::radians(camera.Zoom),
                                                 static_cast<float>(width) / height, 0.05f, 110.0f);
        shader.setMat4("transform", projection * camera.GetViewMatrix());
        shader.setVec3("eye", camera.Position);
        shader.setFloat("uTime", static_cast<float>(now));
        shader.setFloat("storageLightsOut",collectible.lightsOut ? 1.0f : 0.0f);
        shader.setVec3("archivePosition",collectible.position);
        shader.setFloat("storageDoorAngle",storageDoorEntity.rotationY);
        shader.setFloat("uShadowBlink", (shadow.blinkRemaining > 0.0f || storageDoorEntity.glitchRemaining > 0.0f) ? 0.08f : 1.0f);
        const glm::vec2 position(camera.Position.x, camera.Position.z);
        const float forwardRow = (position.y / tileSize - 0.5f) * layout.zSign;
        if (passedHallAt < 0.0 && forwardRow > 5.5f)
            passedHallAt = now;

        if (glm::length(position - layout.storageDoor()) < 1.9f)
        {
            if (nearDoorAt < 0.0) nearDoorAt = now;
        }
        else
            nearDoorAt = -1.0;

        shader.setFloat("returnProgress", passedHallAt < 0.0 ? 0.0f :
                        std::clamp(static_cast<float>((now - passedHallAt) / 2.8), 0.0f, 1.0f));
        shader.setFloat("doorSeconds", nearDoorAt < 0.0 ? -1.0f : static_cast<float>(now - nearDoorAt));
        shader.setMat4("model", glm::mat4(1.0f));
        glBindVertexArray(array);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(mesh.size()));
        if (shadow.isVisible)
        {
            shader.setMat4("model", shadow.model());
            glBindVertexArray(shadowVAO);
            glVertexAttrib1f(1, 30.0f); // dedicated unlit, fogged shadow material
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(shadowVertices.size()));
            glBindVertexArray(array);
            shader.setMat4("model", glm::mat4(1.0f));
        }
        glBindVertexArray(doorVAO);
        shader.setMat4("model",storageDoorEntity.model(0.0f));
        glDrawArrays(GL_TRIANGLES,0,doorFrameCount);
        shader.setMat4("model",storageDoorEntity.model());
        glDrawArrays(GL_TRIANGLES,doorFrameCount,static_cast<GLsizei>(doorVertices.size())-doorFrameCount);
        glBindVertexArray(array);
        shader.setMat4("model",glm::mat4(1.0f));
        {
            glBindVertexArray(collectibleVAO);
            shader.setMat4("model",collectible.model());
            glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(collectibleVertices.size()));
            glBindVertexArray(array);
            shader.setMat4("model",glm::mat4(1.0f));
        }
        drawMinimap(layout, camera, width, height);
        glfwSwapBuffers(window);
        ++frameCount;
        if (titleDirty || now - titleUpdated >= 0.5)
        {
            std::ostringstream title;
            title << "Campus After Hours | " << std::fixed << std::setprecision(1)
                  << frameCount / std::max(now - titleUpdated,0.000001) << " FPS"
                  << std::setprecision(2) << " | (" << camera.Position.x << ", "
                  << camera.Position.y << ", " << camera.Position.z << ')'
                  << (collectible.lightsOut ? " | [Archive: RED | Room: DARK]" : " | [Archive: BLUE | Room: LIT]");
            if(collectible.canInteract(camera.Position))
                title << (collectible.lightsOut ? " | E: restore room lights" : " | E: turn off room lights");
            else if(storageDoorEntity.canInteract(camera.Position))
                title << (storageDoorEntity.obstructed ? " | Door blocked: step back | E: reverse" :
                          storageDoorEntity.isOpen ? " | E: close door" : " | E: open door");
            glfwSetWindowTitle(window, title.str().c_str());
            titleUpdated = now;
            frameCount = 0;
            titleDirty=false;
        }
    }

    glDeleteBuffers(1,&collectibleVBO);
    glDeleteVertexArrays(1,&collectibleVAO);
    glDeleteBuffers(1, &doorVBO);
    glDeleteVertexArrays(1, &doorVAO);
    glDeleteBuffers(1, &shadowVBO);
    glDeleteVertexArrays(1, &shadowVAO);
    glDeleteTextures(1, &graffitiTexture);
    glDeleteBuffers(1, &buffer);
    glDeleteVertexArrays(1, &array);
    glDeleteProgram(shader.ID);
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
