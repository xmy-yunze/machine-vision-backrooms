#ifndef STORAGE_COLLECTIBLE_H
#define STORAGE_COLLECTIBLE_H
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "Door.h"

struct Collectible {
    glm::vec3 position{0.0f};
    float rotationY=0.0f;
    glm::vec3 triggerMin{0.0f};
    glm::vec3 triggerMax{0.0f};
    bool hasEnteredSecretRoom=false;
    bool hasActivated=false;
    bool lightsOut=false;

    glm::mat4 model() const
    {
        return glm::rotate(glm::translate(glm::mat4(1.0f),position),
                           glm::radians(rotationY),glm::vec3(0,1,0));
    }

    bool contains(glm::vec3 eye) const
    {
        return glm::all(glm::greaterThanEqual(eye,triggerMin)) &&
               glm::all(glm::lessThanEqual(eye,triggerMax));
    }
    void updateEntry(glm::vec3 eye,bool interactive=true)
    {
        if(interactive && contains(eye)) hasEnteredSecretRoom=true;
    }
    bool canInteract(glm::vec3 eye) const
    {
        return hasEnteredSecretRoom && contains(eye) &&
               glm::distance(eye,position)<1.0f;
    }
    bool tryInteract(glm::vec3 eye,Door& door,bool unobstructed=true)
    {
        if(!unobstructed || !canInteract(eye)) return false;
        lightsOut=!lightsOut;
        if(!hasActivated) door.closeForTrap();
        hasActivated=true;
        return true;
    }
};
#endif
