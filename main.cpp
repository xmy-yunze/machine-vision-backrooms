#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "Camera.h"
#include "Shader.h"

namespace {
constexpr float tileSize = 3.0f;
constexpr float roomHeight = 3.0f;
constexpr float eyeHeight = 1.65f;
constexpr float playerRadius = 0.24f;

using Tile = std::pair<int, int>;

struct Layout {
    std::set<Tile> tiles;
    int firstTurn = 0;
    int zSign = 1;
    Tile junction;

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
        return -1.8f * std::clamp((x - rampStart) / (rampEnd - rampStart), 0.0f, 1.0f);
    }

    glm::vec2 cartCenter() const
    {
        return {(firstTurn + 0.5f + zSign * 0.60f) * tileSize,
                (3.85f * zSign + 0.5f) * tileSize};
    }

    bool canStand(glm::vec2 position) const
    {
        const auto cart = cartCenter();
        if (std::abs(position.x - cart.x) < 0.61f + playerRadius &&
            std::abs(position.y - cart.y) < 0.41f + playerRadius)
            return false;

        const int left = static_cast<int>(std::floor((position.x - playerRadius) / tileSize));
        const int right = static_cast<int>(std::floor((position.x + playerRadius) / tileSize));
        const int near = static_cast<int>(std::floor((position.y - playerRadius) / tileSize));
        const int far = static_cast<int>(std::floor((position.y + playerRadius) / tileSize));
        for (int x = left; x <= right; ++x)
            for (int z = near; z <= far; ++z)
                if (!contains(x, z))
                    return false;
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
        extend(1, 0, length(random));
        extend(0, 1, length(random));
    }
    extend(1, 0, length(random));

    current = layout.junction;
    extend(1, 0, std::uniform_int_distribution<int>(2, 4)(random));
    return layout;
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
        if (!layout.inHall(x, z) && ((x + z * layout.zSign) % 4 == 1))
            lamps.push_back({{x, z}, false});
    }
    lamps.push_back({{layout.firstTurn, 4 * layout.zSign}, true});
    return lamps;
}


struct Vertex {
    float x, y, z;
    float surface;
};

std::vector<Vertex> generateMesh(const Layout& layout, const std::vector<Lamp>& lamps)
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
        if (!layout.contains(x, z - 1)) quad(a, b, b + up, a + up, 2.0f);
        if (!layout.contains(x + 1, z)) quad(b, c, c + up, b + up, 2.0f);
        if (!layout.contains(x, z + 1)) quad(c, d, d + up, c + up, 2.0f);
        if (!layout.contains(x - 1, z)) quad(d, a, a + up, d + up, 2.0f);

        const Tile tile{x, z};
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
    const float storage = hallCenter - 3.0f * towardExit;
    const float doorFace = backWall - 0.025f * towardExit;
    panel(storage - 0.65f, 0.0f, storage + 0.65f, 2.19f, doorFace, 8.0f);
    panel(storage - 0.59f, 0.025f, storage + 0.59f, 2.12f,
          doorFace - 0.012f * towardExit, 9.0f);
    const float handle = storage + 0.42f * towardExit;
    box({handle - 0.09f, hallFloor + 0.98f, doorFace - 0.06f},
        {handle + 0.09f, hallFloor + 1.02f, doorFace + 0.06f}, 13.0f);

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
    return mesh;
}

void moveCamera(GLFWwindow* window, Camera& camera, const Layout& layout, float seconds)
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
    if (layout.canStand(position + glm::vec2(step.x, 0))) position.x += step.x;
    if (layout.canStand(position + glm::vec2(0, step.y))) position.y += step.y;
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
        box(originX + x * scale, originY + (maxZ - z) * scale, scale, scale, 0.45f, 0.49f, 0.52f);
    const int playerX = originX + static_cast<int>(camera.Position.x * scale / tileSize);
    const int playerY = originY + static_cast<int>((maxZ + 1 - camera.Position.z / tileSize) * scale);
    box(playerX - 2, playerY - 2, 5, 5, 0.98f, 0.64f, 0.18f);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.065f, 0.079f, 0.083f, 1.0f);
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
    const auto mesh = generateMesh(layout, lamps);
    Camera camera({tileSize / 2, eyeHeight, tileSize / 2}, {0, 1, 0}, 0.0f);
    struct MouseState {
        Camera& camera;
        double x = 0, y = 0;
        bool first = true;
    } mouse{camera};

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
        static_cast<MouseState*>(glfwGetWindowUserPointer(handle))->first = true;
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
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.065f, 0.079f, 0.083f, 1.0f);
    glfwSwapInterval(1);
    shader.use();
    shader.setInt("lampCount", static_cast<int>(lamps.size()));
    shader.setVec2("rampBounds", 2.0f * tileSize, (layout.firstTurn - 1) * tileSize);
    for (std::size_t i = 0; i < lamps.size(); ++i)
    {
        const auto& [x, z] = lamps[i].tile;
        const float lightX = (x + 0.5f) * tileSize;
        shader.setVec3("lamps[" + std::to_string(i) + "]", lightX,
                       layout.floor(lightX) + roomHeight - 0.18f, (z + 0.5f) * tileSize);
        shader.setVec3("lampColors[" + std::to_string(i) + "]",
                       lamps[i].warm ? glm::vec3(1.0f, 0.66f, 0.36f) : glm::vec3(0.80f, 0.92f, 1.0f));
    }

    double previousTime = glfwGetTime(), titleUpdated = previousTime;
    int frameCount = 0;
    std::cout << "Layout seed " << seed << ", " << layout.tiles.size() << " tiles" << std::endl;
    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
            break;
        const double now = glfwGetTime();
        moveCamera(window, camera, layout, static_cast<float>(now - previousTime));
        previousTime = now;

        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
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
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(mesh.size()));
        drawMinimap(layout, camera, width, height);
        glfwSwapBuffers(window);
        ++frameCount;
        if (now - titleUpdated >= 0.5)
        {
            std::ostringstream title;
            title << "Campus After Hours | " << std::fixed << std::setprecision(1)
                  << frameCount / (now - titleUpdated) << " FPS"
                  << std::setprecision(2) << " | (" << camera.Position.x << ", "
                  << camera.Position.y << ", " << camera.Position.z << ')';
            glfwSetWindowTitle(window, title.str().c_str());
            titleUpdated = now;
            frameCount = 0;
        }
    }

    glDeleteBuffers(1, &buffer);
    glDeleteVertexArrays(1, &array);
    glDeleteProgram(shader.ID);
    glfwTerminate();
}
