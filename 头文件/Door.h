#ifndef INTERACTIVE_DOOR_H
#define INTERACTIVE_DOOR_H
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

struct Door {
    glm::vec3 position{0.0f}; // hinge at floor level; local +X runs across the leaf
    float baseRotationY = 0.0f; // closed orientation, independent of the opening angle
    float rotationY = 0.0f;
    float targetAngle = 0.0f;
    bool isOpen = false;
    bool obstructed = false;
    float width = 1.2f;
    float height = 2.4f;
    float thickness = 0.12f;
    float corridorWidth = 3.0f;
    float corridorHeight = 3.0f;
    float openDirection = -1.0f;
    float glitchRemaining = 0.0f;
    float animationSpeed = 6.0f;

    glm::mat4 model(float angle) const
    {
        return glm::rotate(glm::translate(glm::mat4(1.0f), position),
                           glm::radians(baseRotationY+angle*openDirection), glm::vec3(0,1,0));
    }
    glm::mat4 model() const { return model(rotationY); }

    glm::vec3 center() const
    {
        return glm::vec3(model()*glm::vec4(width*0.5f,height*0.5f,0,1));
    }

    glm::vec3 toLocal(glm::vec3 p, float angle) const
    {
        const float a=glm::radians(baseRotationY+angle*openDirection), c=std::cos(a), s=std::sin(a);
        const auto d=p-position;
        return {c*d.x-s*d.z,d.y,s*d.x+c*d.z};
    }
    static float boxDistance(glm::vec2 p, glm::vec2 low, glm::vec2 high)
    {
        return glm::length(p-glm::clamp(p,low,high));
    }
    bool leafBlocks(glm::vec2 p, float radius, float angle) const
    {
        const auto q=toLocal({p.x,position.y,p.y},angle);
        return boxDistance({q.x,q.z},{0,-thickness*0.5f},{width,thickness*0.5f}) < radius;
    }
    bool blocks(glm::vec2 p, float radius) const
    {
        if(leafBlocks(p,radius,rotationY)) return true;
        const auto local=toLocal({p.x,position.y,p.y},0.0f);
        const glm::vec2 q(local.x,local.z);
        const float side=(corridorWidth-width)*0.5f;
        return boxDistance(q,{-side,-0.10f},{0,0.10f}) < radius ||
               boxDistance(q,{width,-0.10f},{width+side,0.10f}) < radius;
    }
    bool canInteract(glm::vec3 eye) const
    {
        return glm::distance(eye,center()) < 2.5f;
    }
    void toggle()
    {
        isOpen=!isOpen;
        animationSpeed=6.0f;
        targetAngle=isOpen ? 85.0f : 0.0f;
        glitchRemaining=0.10f;
    }
    void closeForTrap()
    {
        isOpen=false;
        targetAngle=0.0f;
        animationSpeed=18.0f; // fast close, still using collision-checked angular substeps
        glitchRemaining=0.10f;
    }
    void update(float dt, glm::vec2 player, float radius, bool interactive=true)
    {
        if(!interactive || !std::isfinite(dt) || dt<0 || dt>0.1f)
        { glitchRemaining=0; return; }
        glitchRemaining=std::max(0.0f,glitchRemaining-dt);
        obstructed=false;
        // Frame-rate-independent interpolation, with no overshoot.
        const float blend=1.0f-std::exp(-animationSpeed*dt);
        float next=glm::mix(rotationY,targetAngle,blend);
        if(std::abs(next-targetAngle)<0.05f) next=targetAngle;
        const float start=rotationY;
        const int steps=std::max(1,static_cast<int>(std::ceil(std::abs(next-start)/0.75f)));
        for(int i=1;i<=steps;++i)
        {
            const float candidate=start+(next-start)*static_cast<float>(i)/steps;
            // A small margin also keeps handle geometry away from the player.
            if(leafBlocks(player,radius+0.035f,candidate)) { obstructed=true; break; }
            rotationY=candidate;
        }
    }
    static bool rayBox(glm::vec3 from, glm::vec3 to, glm::vec3 low, glm::vec3 high)
    {
        float enter=0,leave=1;
        for(int axis=0;axis<3;++axis)
        {
            const float d=to[axis]-from[axis];
            if(std::abs(d)<1e-7f) { if(from[axis]<low[axis] || from[axis]>high[axis]) return false; }
            else
            {
                float a=(low[axis]-from[axis])/d,b=(high[axis]-from[axis])/d;
                if(a>b) std::swap(a,b);
                enter=std::max(enter,a); leave=std::min(leave,b);
                if(enter>leave) return false;
            }
        }
        return true;
    }
    bool occludes(glm::vec3 from, glm::vec3 to) const
    {
        if(rayBox(toLocal(from,rotationY),toLocal(to,rotationY),
                  {0,0.02f,-thickness*0.5f},{width,height,thickness*0.5f})) return true;
        const float side=(corridorWidth-width)*0.5f;
        from=toLocal(from,0.0f); to=toLocal(to,0.0f);
        return rayBox(from,to,{-side,0,-0.10f},{0,corridorHeight,0.10f}) ||
               rayBox(from,to,{width,0,-0.10f},{width+side,corridorHeight,0.10f}) ||
               rayBox(from,to,{0,height,-0.10f},{width,corridorHeight,0.10f});
    }
};
#endif
