#ifdef NDEBUG
#undef NDEBUG
#endif
#define main backroomsApplicationMain
#include "../main.cpp"
#undef main
#include <cassert>
int main()
{
    for(unsigned seed=0;seed<1000;++seed)
    {
        const auto map=generateLayout(seed);
        auto door=placeStorageDoor(map);
        const float centerX=map.storageDoor().x,z=door.position.z;
        const glm::vec3 before(centerX,door.position.y+eyeHeight,z-2.0f*map.zSign);
        const glm::vec3 after(centerX,door.position.y+eyeHeight,z+2.0f*map.zSign);
        assert(door.canInteract(before));
        assert(door.canInteract(door.center()+glm::vec3(0,0,2.49f)));
        assert(!door.canInteract(door.center()+glm::vec3(0,0,2.51f)));
        assert(!door.canInteract(before+glm::vec3(0,0,-10.0f*map.zSign)));
        assert(map.canStand({before.x,before.z})&&map.canStand({after.x,after.z}));
        const auto room=map.storageTile();
        const float portalZ=map.storageDoor().y;
        for(float x=room.first*3.0f+0.25f;x<(room.first+1)*3.0f-0.24f;x+=0.03f)
            assert(!map.canStand({x,portalZ}) || door.blocks({x,z},playerRadius));
        assert(map.connected(room,map.storageEntranceTile()));
        assert(!map.connected(room,{map.firstTurn,5*map.zSign}));
        // The former EXIT isolation door and its collision are gone.
        const glm::vec2 exit((map.firstTurn+0.5f)*tileSize,(5*map.zSign+0.5f)*tileSize);
        assert(map.canStand(exit) && !door.blocks(exit,playerRadius));
        // Adjacent occupied tiles still have a solid side partition.
        const float wallX=map.zSign>0 ? (room.first+1)*tileSize : room.first*tileSize;
        const glm::vec2 sideWall(wallX,(room.second+0.5f)*tileSize);
        assert(!map.canStand(sideWall));
        assert(!shadowLineOfSight(map,{sideWall.x-0.6f,door.position.y+eyeHeight,sideWall.y},
                                     {sideWall.x+0.6f,door.position.y+eyeHeight,sideWall.y},&door));
        // Wallpaper outside the original aperture must remain opaque.
        const float outsideX=room.first*tileSize+0.35f;
        assert(!shadowLineOfSight(map,{outsideX,door.position.y+eyeHeight,portalZ-0.6f},
                                     {outsideX,door.position.y+eyeHeight,portalZ+0.6f}));
        assert(shadowLineOfSight(map,before,after));
        assert(!shadowLineOfSight(map,before,after,&door));
        door.toggle();
        assert(door.glitchRemaining==0.1f && door.isOpen && door.targetAngle==85.0f);
        for(int n=0;n<200;++n) door.update(0.016f,{before.x,before.z},playerRadius);
        assert(std::abs(door.rotationY-door.targetAngle)<0.01f);
        assert(!door.blocks({centerX,z},playerRadius));
        for(int n=0;n<=100;++n)
        {
            const auto p=before+(after-before)*(n/100.0f);
            assert(map.canStand({p.x,p.z}) && !door.blocks({p.x,p.z},playerRadius));
        }
        assert(door.center().z*map.zSign>door.position.z*map.zSign);
        assert(shadowLineOfSight(map,before,after,&door));
        const auto hinge=door.model()*glm::vec4(0,0,0,1);
        assert(glm::length(glm::vec3(hinge)-door.position)<1e-5f);
        const auto middle=glm::vec3(door.model()*glm::vec4(door.width*0.5f,0,0,1));
        assert(door.blocks({middle.x,middle.z},playerRadius));
        door.toggle();
        for(int n=0;n<200;++n) door.update(0.016f,{centerX,z},playerRadius);
        assert(door.obstructed && !door.leafBlocks({centerX,z},playerRadius,door.rotationY));
        const float pausedAngle=door.rotationY;
        door.update(0.05f,{before.x,before.z},playerRadius,false);
        assert(door.rotationY==pausedAngle && door.glitchRemaining==0);
        for(int n=0;n<200;++n) door.update(0.016f,{before.x,before.z},playerRadius);
        assert(std::abs(door.rotationY)<0.01f);
        GLsizei frame=0; const auto mesh=generateDoorMesh(door,frame);
        assert(frame==108 && mesh.size()>static_cast<std::size_t>(frame));
        for(const auto& v:mesh) assert(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z));
        auto item=placeStorageCollectible(map);
        auto trapDoor=placeStorageDoor(map);
        const auto table=map.storageCrates()[0];
        const glm::vec3 itemEye(item.position.x,trapDoor.position.y+eyeHeight,
            table.center.y-map.zSign*(table.half.y+playerRadius+0.08f));
        for(const auto& crate:map.storageCrates()) assert(!map.canStand(crate.center));
        assert(map.canStand({itemEye.x,itemEye.z}));
        assert(std::abs(item.position.y-0.045f-trapDoor.position.y-Layout::storageCrateTop)<0.0001f);
        assert(!item.canInteract(itemEye));
        item.updateEntry(before);
        assert(!item.hasEnteredSecretRoom && !item.tryInteract(before,trapDoor));
        item.updateEntry(itemEye,false);
        assert(!item.hasEnteredSecretRoom);
        item.updateEntry(itemEye);
        assert(item.hasEnteredSecretRoom && item.canInteract(itemEye));
        assert(!item.canInteract(itemEye+glm::vec3(1.1f,0,0)));
        trapDoor.toggle();
        for(int n=0;n<200;++n) trapDoor.update(0.016f,{before.x,before.z},playerRadius);
        assert(shadowLineOfSight(map,itemEye,item.position,&trapDoor));
        assert(!item.tryInteract(itemEye,trapDoor,false) && !item.hasActivated);
        assert(item.tryInteract(itemEye,trapDoor) && item.hasActivated);
        assert(!trapDoor.isOpen && trapDoor.targetAngle==0 && trapDoor.animationSpeed==18.0f);
        for(int n=0;n<120;++n) trapDoor.update(0.016f,{itemEye.x,itemEye.z},playerRadius);
        assert(trapDoor.rotationY==0 && !trapDoor.obstructed);
        trapDoor.toggle(); // player can always reopen and escape
        assert(item.lightsOut);
        assert(!item.tryInteract(before,trapDoor) && item.lightsOut);
        assert(!item.tryInteract(itemEye,trapDoor,false) && item.lightsOut);
        assert(item.tryInteract(itemEye,trapDoor) && !item.lightsOut && trapDoor.isOpen);
        assert(item.hasActivated);
        assert(item.tryInteract(itemEye,trapDoor) && item.lightsOut && trapDoor.isOpen);
        assert(item.tryInteract(itemEye,trapDoor) && !item.lightsOut && trapDoor.isOpen);
        for(int n=0;n<200;++n) trapDoor.update(0.016f,{itemEye.x,itemEye.z},playerRadius);
        // From the corner, return to the door's centerline before crossing its narrow frame.
        const glm::vec3 approach(before.x,itemEye.y,map.storageDoor().y+map.zSign*0.9f);
        for(const auto& segment: {std::pair{itemEye,approach},std::pair{approach,before}})
        for(int n=0;n<=100;++n)
        {
            const auto p=segment.first+(segment.second-segment.first)*(n/100.0f);
            assert(map.canStand({p.x,p.z}) && !trapDoor.blocks({p.x,p.z},playerRadius));
        }
        const auto lamps=placeLamps(map);
        assert(lamps.size()<=32 && lamps[lamps.size()-2].tile==map.storageTile() && lamps.back().warm);
        int roomLights=0;
        for(const auto& lamp:lamps) if(lamp.tile==map.storageTile()) ++roomLights;
        assert(roomLights==1);
        const auto itemMesh=generateCollectibleMesh();
        assert(itemMesh.size()==108);
        for(const auto& v:itemMesh)
        {
            assert(v.surface==35 || v.surface==36);
            const auto world=item.model()*glm::vec4(v.x,v.y,v.z,1);
            const auto lid=map.storageCrates()[1];
            assert(std::abs(world.x-lid.center.x)<=lid.half.x);
            assert(std::abs(world.z-lid.center.y)<=lid.half.y);
            assert(world.y>=trapDoor.position.y+Layout::storageCrateTop-0.0001f);
        }
        assert(map.riseTile>map.branchEnd.first);
        assert(map.slopeDirection(map.riseTile)==1);
        for(const auto& spawn:placeShadowSpawns(map))
            assert(spawn.feet.y==map.floor(spawn.feet.x));
    }
    Door timingA,timingB;timingA.toggle();timingB.toggle();
    for(int n=0;n<30;++n) timingA.update(1.0f/30,{5,5},0.24f);
    for(int n=0;n<120;++n) timingB.update(1.0f/120,{5,5},0.24f);
    assert(std::abs(timingA.rotationY-timingB.rotationY)<0.001f);
    Layout corner;corner.firstTurn=100;corner.tiles={{0,0},{1,0},{1,1}};
    assert(!shadowLineOfSight(corner,{1.5f,1.4f,1.51f},{4.5f,1.4f,4.51f}));
    assert(!shadowLineOfSight(corner,{1.5f,1.4f,1.5f},{4.5f,1.4f,4.5f}));
    ShadowEntity shadow({{{0,0,10},0},{{20,0,0},0}},42);
    const auto clear=[](glm::vec3,glm::vec3){return true;};
    for(int n=0;n<8;++n)shadow.update({0,1.4f,0},{0,0,1},0.1f,clear);
    shadow.update({0,1.4f,0},{0,0,1},0.016f,clear,false);
    assert(shadow.isVisible&&shadow.stareTimer==0);
    for(int n=0;n<13&&shadow.isVisible;++n)shadow.update({0,1.4f,0},{0,0,1},0.1f,clear);
    assert(!shadow.isVisible);
    std::cout<<"PASS: collectible entry/range/occlusion, one-shot trap, fast close, reopen/escape, unique room lamp;  1000 original STORES door placements and room apertures, proximity, closed barrier/open passage, hinge pivot, OBB, door LOS, anti-crush, pause, 30/120 FPS; slope/shadow/DDA integration\n";
}
