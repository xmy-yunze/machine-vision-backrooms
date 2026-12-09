#ifndef SHADOW_ENTITY_H
#define SHADOW_ENTITY_H

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <utility>
#include <vector>

struct ShadowSpawn {
    glm::vec3 feet;
    float yaw = 0.0f;
};

// All vertices are generated in local metres; no model or texture files.
inline std::vector<glm::vec3> buildShadowGeometry()
{
    std::vector<glm::vec3> vertices;
    const auto quad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
        for (const auto& p : {a, b, c, a, c, d}) vertices.push_back(p);
    };
    const auto box = [&](glm::vec3 low, glm::vec3 high) {
        const glm::vec3 a(low.x, low.y, low.z), b(high.x, low.y, low.z);
        const glm::vec3 c(high.x, high.y, low.z), d(low.x, high.y, low.z);
        const glm::vec3 e(low.x, low.y, high.z), f(high.x, low.y, high.z);
        const glm::vec3 g(high.x, high.y, high.z), h(low.x, high.y, high.z);
        quad(a, d, c, b); quad(e, f, g, h);
        quad(a, e, h, d); quad(b, c, g, f);
        quad(d, h, g, c); quad(a, b, f, e);
    };
    box({-0.13f, 0.94f, -0.095f}, {0.13f, 1.75f, 0.095f}); // thin torso
    box({-0.15f, 1.59f, -0.085f}, {0.15f, 1.73f, 0.085f}); // shoulders
    box({-0.12f, 0.02f, -0.065f}, {-0.035f, 1.02f, 0.065f});
    box({0.035f, 0.02f, -0.065f}, {0.12f, 1.02f, 0.065f});
    box({-0.21f, 0.43f, -0.05f}, {-0.15f, 1.65f, 0.05f}); // below-knee hands
    box({0.15f, 0.39f, -0.05f}, {0.21f, 1.65f, 0.05f});
    box({-0.045f, 1.72f, -0.045f}, {0.045f, 1.83f, 0.045f});

    // Tilted eight-sided ellipsoid head, top just below 2.1 metres.
    constexpr int rings = 6, sides = 8;
    constexpr float pi = 3.14159265359f;
    const auto head = [&](int ring, int side) {
        const float latitude = -pi * 0.5f + pi * ring / rings;
        const float longitude = 2.0f * pi * side / sides;
        const glm::vec3 p(0.12f * std::cos(latitude) * std::cos(longitude),
                          0.165f * std::sin(latitude),
                          0.105f * std::cos(latitude) * std::sin(longitude));
        constexpr float tilt = -0.23f;
        return glm::vec3(std::cos(tilt) * p.x - std::sin(tilt) * p.y + 0.035f,
                         std::sin(tilt) * p.x + std::cos(tilt) * p.y + 1.925f, p.z);
    };
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < sides; ++s)
        {
            // One triangle at each pole avoids degenerate triangles.
            if (r == 0)
                for (const auto& p : {head(r, s), head(r + 1, s + 1), head(r + 1, s)})
                    vertices.push_back(p);
            else if (r == rings - 1)
                for (const auto& p : {head(r, s), head(r, s + 1), head(r + 1, s)})
                    vertices.push_back(p);
            else
                quad(head(r, s), head(r, s + 1), head(r + 1, s + 1), head(r + 1, s));
        }
    return vertices;
}

struct ShadowEntity {
    std::vector<ShadowSpawn> spawns;
    std::size_t activeSpawn = 0;
    bool isVisible = false;
    float stareTimer = 0.0f;
    float blinkRemaining = 0.0f;
    float respawnCooldown = 5.0f;
    std::mt19937 random;

    ShadowEntity(std::vector<ShadowSpawn> points, unsigned int seed)
        : spawns(std::move(points)), isVisible(!spawns.empty()), random(seed) {}

    glm::vec3 focus() const { return spawns[activeSpawn].feet + glm::vec3(0, 1.40f, 0); }

    glm::mat4 model() const
    {
        auto m = glm::translate(glm::mat4(1.0f), spawns[activeSpawn].feet);
        return glm::rotate(m, spawns[activeSpawn].yaw, glm::vec3(0, 1, 0));
    }

    void resetStareTimer() { stareTimer = 0.0f; }

    // lineOfSight prevents accumulating stare time through opaque corridor walls.
    template<class LineOfSight>
    void update(glm::vec3 eye, glm::vec3 cameraFront, float dt, LineOfSight lineOfSight, bool interactive = true)
    {
        if (!interactive || !std::isfinite(dt) || dt < 0.0f || dt > 0.1f)
        {
            resetStareTimer();
            blinkRemaining = 0.0f; // Do not resume a stale blackout after returning.
            return;
        }
        blinkRemaining = std::max(0.0f, blinkRemaining - dt);
        if (spawns.empty()) return;
        const glm::vec3 offset = focus() - eye;
        const float dist = glm::length(offset);
        const float dotProduct = dist > 0.0001f ? glm::dot(cameraFront, offset / dist) : 1.0f;
        if (isVisible)
        {
            const bool looking = dotProduct > 0.92f && lineOfSight(eye, focus());
            stareTimer = looking ? stareTimer + dt : 0.0f;
            if (dist < 6.0f || stareTimer > 1.2f)
            {
                isVisible = false;
                stareTimer = 0.0f;
                blinkRemaining = 0.10f; // a short light dip masks the instant disappearance
                respawnCooldown = 5.0f;
            }
            return;
        }

        respawnCooldown = std::max(0.0f, respawnCooldown - dt);
        // Leave the vanished location at least 15 m behind before trying again.
        if (dist <= 15.0f || dotProduct >= 0.0f || respawnCooldown > 0.0f) return;
        respawnCooldown = 5.0f; // probability per attempt, never per rendered frame
        if (!std::bernoulli_distribution(0.35)(random)) return;
        std::vector<std::size_t> candidates;
        for (std::size_t i = 0; i < spawns.size(); ++i)
        {
            if (i == activeSpawn) continue;
            const auto target = spawns[i].feet + glm::vec3(0, 1.40f, 0);
            const auto delta = target - eye;
            const float distance = glm::length(delta);
            if (distance < 8.0f || distance > 32.0f) continue;
            // Never visibly pop into the player's forward view.
            if (glm::dot(cameraFront, delta / distance) > 0.0f && lineOfSight(eye, target)) continue;
            candidates.push_back(i);
        }
        if (candidates.empty()) return;
        activeSpawn = candidates[std::uniform_int_distribution<std::size_t>(0, candidates.size() - 1)(random)];
        isVisible = true;
        stareTimer = 0.0f;
    }
};
#endif
