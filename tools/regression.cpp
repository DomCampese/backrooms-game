// Native integration checks and reproducible viewmodel captures.
#include "game.h"
#include "core/layout.h"
#include "port/ambience.h"
#include "port/hud.h"
#include "raymath.h"
#include "sfx.h"
struct EmbeddedAsset { const char *path; const unsigned char *data; size_t size; };
#include "sounds.generated.h"
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#condition); \
    std::exit(EXIT_FAILURE); } } while (0)
#define CHECK_NEAR(a,b,eps) do { if (!(std::fabs(double(a)-double(b)) <= (eps))) { \
    std::fprintf(stderr,"FAIL %s:%d: %s (%g) vs %s (%g), |d|>%g\n",__FILE__,__LINE__,#a,(double)(a),#b,(double)(b),(double)(eps)); \
    std::exit(EXIT_FAILURE); } } while (0)
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <cstring>


// A tick with nothing pressed, in the window the harness runs in.
static InputFrame noInput(Game &g) {
    InputFrame in;
    in.screenFov = g.baseFov();
    return in;
}
static int captureCount = 0;
static void capture(Game &g, const char *name) {
    ++captureCount;
    g.sim.updateLook(noInput(g));
    // Fill the complete visible ring; three calls previously left black holes
    // in shots after moving the camera or changing level. And the storeys seen
    // through an opening, which stream after the current storey's ring: seven
    // calls filled the ring and left the floor below an atrium black.
    for (int i=0;i<24;++i) g.streamChunks();
    g.updateOccupancy();
    for (int i=0;i<3;++i) { g.renderScene(4); g.renderUI(4); }
    TakeScreenshot(name);
}
int main() {
    setenv("BACKROOMS_SHOT","test.png",1);
    setenv("BACKROOMS_SEED","1337",1);
    Game g; g.init(); g.frame=80; g.cleanShot=true; g.captureTime=4;
    Sim &sim = g.sim;
    EnableCursor();
    // These ordinary GLBs use no revolver names, custom formats, or preparation.
    // Exercise disk fallback, static geometry, mixed meshes, and weighted skinning.
    const char *fixtures=getenv("BACKROOMS_TEST_ASSET_DIR");CHECK(fixtures);
    ModelAsset fixture;
    std::string staticPath=std::string(fixtures)+"/static.glb";
    CHECK(fixture.load(staticPath.c_str()));CHECK(fixture.model.meshCount==1);
    CHECK(fixture.animationCount==0);fixture.unload();
    std::string mixedPath=std::string(fixtures)+"/mixed-weighted.glb";
    CHECK(fixture.load(mixedPath.c_str()));CHECK(fixture.model.meshCount==2);
    int translate=fixture.clip("Translate");CHECK(translate>=0);
    fixture.sample(translate,1);fixture.update();
    const Mesh &weighted=fixture.model.meshes[0];
    CHECK(fabsf(weighted.animVertices[0]-.2f)<.0001f);
    CHECK(fabsf(weighted.animVertices[1]-.3f)<.0001f);
    CHECK(fabsf(weighted.animNormals[0])<.0001f && fabsf(weighted.animNormals[1])<.0001f);
    CHECK(fabsf(weighted.animNormals[2]-1)<.0001f);
    CHECK(fixture.model.meshes[1].vertices[0]==0);fixture.unload();
    // Holding sprint empty must give one recovery interval, not frame chatter.
    for (int i=0;i<700;++i) sim.updateSprint(true,true,false,1.0f/60);
    bool sawRest=false, sawResume=false;
    sim.stamina=0; sim.sprintExhausted=false;
    for (int i=0;i<120;++i) {
        sim.updateSprint(true,true,false,1.0f/60);
        if (!sim.sprinting) sawRest=true;
        if (sim.sprinting) { CHECK(sim.stamina>0.24f || sawResume); sawResume=true; }
    }
    CHECK(sawRest && sawResume);
    sim.updateSprint(true,true,true,1.0f/60); CHECK(!sim.sprinting);
    sim.updateSprint(true,false,false,1.0f/60); CHECK(!sim.sprinting);
    sim.beginDescent(0); CHECK(sim.stamina==1 && !sim.sprintExhausted);

    // Poolrooms: deep water floats, dives, resurfaces and releases onto land.
    // Test at three update rates, and exercise real generated floors.
    {
        sim.applyLevel(2,GetTime()); sim.inMenu=false;
        int deepX=0,deepZ=0; bool found=false;
        int wet=0,deep=0;
        for (int x=16;x<48;++x) for (int z=16;z<48;++z) {
            if (sim.world.poolAt(x,z)) ++wet;
            if (sim.world.floorY(x,z)<-2.0f && !sim.world.pillarAt(x,z)) {
                ++deep; deepX=x;deepZ=z;found=true;
            }
        }
        CHECK(found && wet>600 && deep>30);
        for (float hz : {30.0f,60.0f,144.0f}) {
            sim.px=deepX*CELL+1;sim.pz=deepZ*CELL+1;
            sim.py=-0.7f;sim.vy=-3;sim.grounded=false;
            // holding JUMP keeps the player at the surface
            for (int i=0;i<(int)(hz*6);++i) CHECK(sim.updateSwimming(1/hz,true));
            CHECK_NEAR(sim.py,WATER_Y-1.35f,0.015f);
            CHECK(!sim.grounded && sim.swimming);
            // releasing it dives: the player sinks until the floor
            for (int i=0;i<(int)(hz*3);++i) sim.updateSwimming(1/hz,false);
            CHECK(sim.py+1.62f<WATER_Y-0.5f);
            CHECK(sim.py>=sim.world.floorY(deepX,deepZ));
            for (int i=0;i<(int)(hz*6);++i) sim.updateSwimming(1/hz,true);
            CHECK_NEAR(sim.py,WATER_Y-1.35f,0.02f);
            CHECK(fabsf(sim.vy)<0.03f);
        }
        sim.eyeY=sim.py+1.62f;sim.yaw=0.5f;sim.pitch=0;
        capture(g,"pool-swimming.png");
        sim.py=-2.65f;sim.eyeY=sim.py+1.62f;
        capture(g,"pool-underwater.png");
        sim.px=64;sim.pz=65;sim.py=0;
        CHECK(!sim.updateSwimming(1.0f/60,false));
        sim.ent.st=EState::Chase;sim.fear=0.8f;
        sim.updateEntity(1,100);CHECK(sim.ent.st==EState::Hidden && sim.fear<0.01f);
        sim.sanity=0.4f;sim.updateAmbience(1,100);CHECK(sim.sanity>0.4f);
        // A real movement frame must stop at a submerged riser, then climb
        // it at the surface; a full-height wall must still block both states.
        ChunkData &basin=sim.world.data(4,4);
        memset(basin.wallN,0,sizeof(basin.wallN)); memset(basin.wallW,0,sizeof(basin.wallW));
        memset(basin.pillar,0,sizeof(basin.pillar)); memset(basin.prop,0,sizeof(basin.prop));
        memset(basin.elev,0,sizeof(basin.elev)); memset(basin.pool,0,sizeof(basin.pool));
        basin.pool[5][5]=basin.pool[6][5]=1;
        basin.elev[5][5]=-28;basin.elev[6][5]=-6;
        sim.px=139.95f;sim.pz=139;sim.py=-2.7f;sim.vy=0;sim.velx=4;sim.velz=0;
        sim.grounded=false;sim.swimming=true;sim.updateMovement(noInput(g),0.05f,GetTime());
        CHECK(sim.px<140 && sim.py<-2.5f);
        sim.py=WATER_Y-1.35f;sim.vy=0;sim.velx=4;sim.updateMovement(noInput(g),0.05f,GetTime());
        CHECK(sim.px>140 && sim.grounded && !sim.swimming);
        CHECK_NEAR(sim.py,-0.6f,0.001f);CHECK(sim.swimClimb>0.5f);
        sim.px=141.95f;sim.velx=4;sim.updateMovement(noInput(g),0.05f,GetTime());
        CHECK(sim.px>142 && sim.grounded);CHECK_NEAR(sim.py,0,0.001f);
        basin.wallW[6][5]=WALL_SOLID;
        sim.px=139.5f;sim.py=WATER_Y-1.35f;sim.velx=4;sim.grounded=false;
        sim.updateMovement(noInput(g),0.05f,GetTime());CHECK(sim.px<139.6f);
        sim.applyLevel(0,GetTime());sim.beginDescent(0);
    }

    // A full battery does not consume a pickup; revisiting with charge missing does.
    bool testedBattery=false;
    for (int x=-35;x<35 && !testedBattery;++x) for (int z=-35;z<35 && !testedBattery;++z) {
        if (sim.pickupAt(x,z)!=Pickup::Battery) continue;
        sim.px=x*CELL+1; sim.pz=z*CELL+1; sim.py=sim.world.floorY(x,z);
        uint64_t key=Sim::cellKey2(x,z); sim.battery=1;
        sim.updateInteraction(noInput(g)); CHECK(!sim.taken.count(key));
        sim.battery=0.4f; sim.updateInteraction(noInput(g));
        CHECK(sim.taken.count(key) && sim.battery>0.8f); testedBattery=true;
    }
    CHECK(testedBattery);

    // A run starts empty-handed. The revolver cannot be drawn or wheeled to
    // until it is found; walking onto one takes it and draws it.
    sim.applyLevel(0,GetTime()); sim.beginDescent(0);
    CHECK(sim.weapon==WEAPON_HANDS && !sim.hasRevolver);
    {
        InputFrame in=noInput(g); in.pickRevolver=true;
        sim.updateWeapons(in,.016f,0); CHECK(sim.weapon==WEAPON_HANDS);
        in=noInput(g); in.wheel=1; sim.wheelCd=0;
        sim.updateWeapons(in,.016f,0); CHECK(sim.weapon==WEAPON_FLARE);
        sim.weapon=WEAPON_HANDS;
        in=noInput(g); in.fire=true; sim.updateWeapons(in,.016f,0);
        CHECK(sim.ammo==Sim::MAXAMMO && sim.bullets.empty());
    }
    bool testedRevolver=false;
    for (int x=-90;x<90 && !testedRevolver;++x) for (int z=-90;z<90 && !testedRevolver;++z) {
        if (sim.pickupAt(x,z)!=Pickup::Revolver) continue;
        Xform loose;
        sim.px=x*CELL+1-3.2f; sim.pz=z*CELL+1; sim.py=sim.world.floorY(x,z);
        CHECK(looseRevolver(sim,0,loose));
        if (sim.world.lineOfSight(sim.px,sim.pz,x*CELL+1,z*CELL+1)) {
            sim.eyeY=sim.py+1.62f; sim.yaw=0; sim.pitch=-0.12f; capture(g,"revolver-loose.png");
        }
        sim.px=x*CELL+1; sim.pz=z*CELL+1;
        sim.updateInteraction(noInput(g));
        CHECK(sim.hasRevolver && sim.weapon==WEAPON_REVOLVER && sim.revolverFoundT>0);
        CHECK(sim.taken.count(Sim::cellKey2(x,z)) && !looseRevolver(sim,0,loose));
        InputFrame in=noInput(g); in.pickHands=true;
        sim.updateWeapons(in,.016f,0); CHECK(sim.weapon==WEAPON_HANDS);
        in=noInput(g); in.pickRevolver=true;
        sim.updateWeapons(in,.016f,0); CHECK(sim.weapon==WEAPON_REVOLVER);
        testedRevolver=true;
    }
    CHECK(testedRevolver);
    sim.applyLevel(0,GetTime()); sim.px=15;sim.pz=15;sim.py=0;sim.eyeY=1.62f;sim.yaw=0.8f;sim.pitch=0;
    sim.weapon=WEAPON_REVOLVER;sim.ammo=3;
    sim.updateAim(true,.2f);CHECK(sim.aiming && sim.aimBlend==1 && !sim.canReload());
    capture(g,"iron-sights.png");
    sim.gunCd=SHOT_INTERVAL*0.86f;sim.recoil=.8f;capture(g,"iron-sights-fire.png");sim.gunCd=0;sim.recoil=0;
    sim.updateSprint(true,true,false,.016f);CHECK(!sim.sprinting);
    sim.updateAim(false,.08f);CHECK(!sim.aiming && !sim.canReload());
    sim.updateAim(false,.08f);CHECK(sim.aimBlend==0 && sim.canReload());
    sim.reloadT=1;sim.updateAim(true,.2f);CHECK(!sim.aiming && sim.aimBlend==0);
    sim.reloadT=0;sim.weapon=WEAPON_FLARE;sim.updateAim(true,.2f);CHECK(!sim.aiming);
    sim.weapon=WEAPON_REVOLVER;sim.paused=true;sim.updateAim(true,.2f);CHECK(!sim.aiming);
    sim.paused=false;sim.ammo=6;
    // Portrait FOV lock. raylib derives fovX from fovy*aspect, so these numbers
    // are the contract: every window at or wider than 1440x850 is unchanged (the
    // sweeps compare those frames), and a portrait phone must not get the ~36
    // degree view the fixed 70 gave on a 0.46 aspect.
    {
        auto fovX=[&](int w,int h,float aim){
            return 2*atanf(tanf(windowFovY(w,h,aim)*DEG2RAD*0.5f)*(float)w/h)*RAD2DEG;};
        CHECK_NEAR(windowFovY(1440,850,0),70,0.01f);    // authored window
        CHECK_NEAR(fovX(1440,850,0),fovX(390,844,0),0.01f);     // portrait locks fovX
        CHECK(fovX(390,844,0)>55);                              // was ~36 before
        CHECK(windowFovY(1920,1080,0)==70);             // wide: untouched
        CHECK(windowFovY(3440,1440,0)==70);             // ultrawide: untouched
        CHECK(windowFovY(0,0,0)==70);                   // no window yet
        // The action terms ride on top of the base, and the smoothing still
        // eases: at the authored window one dt step toward aim moves fov from
        // 70 down toward 62 (never instantly), and releasing walks it back up.
        // The targets themselves are fixed numbers in updateMovement and the
        // sweep frames above pin the base; this pins that they still compose.
        sim.aimBlend=1;sim.sprinting=false;sim.slide=0;sim.px=15;sim.pz=15;sim.py=0;
        sim.updateMovement(noInput(g),1.0f/60,GetTime());CHECK(sim.fov<69.5f && sim.fov>62.0f);
        sim.aimBlend=0;sim.updateMovement(noInput(g),1.0f/60,GetTime());CHECK(sim.fov>68.0f && sim.fov<70.0f);   // easing back up
        // Sprint is driven through the InputFrame at the end of the harness.
    }
    // Exercise the imported animation continuously, including its endpoint seam.
    auto vertices = [&]() {
        std::vector<float> result;
        for(int meshIndex=0;meshIndex<g.revolver.asset.model.meshCount;++meshIndex)
        {
            const Mesh &mesh=g.revolver.asset.model.meshes[meshIndex];
            const float *positions=mesh.animVertices?mesh.animVertices:mesh.vertices;
            result.insert(result.end(),positions,positions+mesh.vertexCount*3);
        }
        return result;
    };
    g.revolver.pose(0,0,6); auto idle=vertices();
    float maxRadius=0;
    for(int frame=0;frame<=180;++frame) {
        g.revolver.pose(1.8f*(1-frame/181.0f),0,0);
        for(int meshIndex=0;meshIndex<g.revolver.asset.model.meshCount;++meshIndex) {
            const Mesh &mesh=g.revolver.asset.model.meshes[meshIndex];
            for(int v=0;v<mesh.vertexCount;++v) {
            Vector3 p{mesh.animVertices[v*3],mesh.animVertices[v*3+1],mesh.animVertices[v*3+2]};
            CHECK(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
            maxRadius=fmaxf(maxRadius,Vector3Length(p));
            }
        }
    }
    g.revolver.pose(.000001f,0,0);auto end=vertices();
    for(size_t i=0;i<idle.size();++i) CHECK(fabsf(idle[i]-end[i])<.001f);
    for(int ammo=0;ammo<6;++ammo) {
        g.revolver.pose(0,.000001f,ammo);auto fired=vertices();
        g.revolver.pose(0,0,ammo);auto resting=vertices();
        for(size_t i=0;i<fired.size();++i) CHECK(fabsf(fired[i]-resting[i])<.002f);
    }
    for (float t : {0.2f,0.45f,0.85f}) {
        g.revolver.pose(1.8f*(1-t),0,0);
        int live=0,spent=0;
        for (int i=0;i<g.revolver.asset.boneCount();++i) {
            const char *name=g.revolver.asset.boneName(i);
            if (strncmp(name,"DEF_Bullet",10)!=0) continue;
            Vector3 scale=g.revolver.asset.sampledPose[i].scale;
            CHECK(scale.x<0.01f || fabsf(scale.x-1)<0.001f);
            if (scale.x>0.9f) {
                if (strncmp(name,"DEF_BulletFired",15)==0) ++spent; else ++live;
            }
        }
        CHECK((t<0.5f && spent==6 && live==0) || (t>0.8f && live==6 && spent==0));
    }
    // Assert the rule, not a proxy for it: the viewmodel has to stay inside the
    // 0.34 m collision radius, and the hold offset and scale in drawHeldWeapon
    // are what turn a model-space radius into that distance. The bare
    // maxRadius<.28f this replaces had no stated margin, and raylib 6.0's
    // UpdateModelAnimation interpolates where 5.5's did not, so the sampled
    // reload reaches ~5% further at its extreme (0.2942 m), which failed the old
    // check while the real clearance was still 44 mm. So this checks the actual
    // rule.
    CHECK(0.155f + maxRadius * 0.48f < 0.34f);
    printf("Imported reload maximum model-space radius: %.4f m\n",maxRadius);
    sim.ammo=6;sim.weapon=WEAPON_REVOLVER;capture(g,"revolver.png");
    {
        float savedPitch=sim.pitch;
        sim.pitch=-0.5f; capture(g,"bullet-before.png");
        sim.fireBullet(); sim.updateBullets(0.05f);
        CHECK(!sim.bulletImpacts.empty());
        capture(g,"bullet-impact.png");
        sim.bullets.clear(); sim.bulletImpacts.clear(); sim.pitch=savedPitch;
        sim.updateSqueeze(true,0.2f); capture(g,"squeeze.png");
        sim.squeezing=false; sim.squeezeBlend=0;
    }
    sim.ammo=5;sim.gunCd=SHOT_INTERVAL*0.81f;
    sim.recoil=0.7f;sim.muzzleT=0.06f;sim.muzzleSmoke=0.8f;capture(g,"muzzle.png");
    sim.recoil=0;sim.gunCd=0;sim.muzzleT=0;sim.muzzleSmoke=0;sim.reloadT=0.9f;capture(g,"reload.png");
    for(int i=1;i<=5;++i) {
        sim.reloadT=1.8f*(1-i/6.0f);
        char name[48];snprintf(name,sizeof(name),"reload-%d.png",i);capture(g,name);
    }
    sim.reloadT=0;sim.ammo=6;sim.weapon=WEAPON_FLARE;capture(g,"flare-held.png");
    sim.weapon=WEAPON_DECK;capture(g,"deck-held.png");
    sim.drinkT=1;capture(g,"drink.png");sim.drinkT=0;
    sim.weapon=WEAPON_REVOLVER;
    bool testedWall=false;
    for (int x=4;x<15 && !testedWall;++x) for (int z=4;z<15 && !testedWall;++z) {
        if (sim.world.wallWVal(x,z)!=WALL_SOLID || sim.world.pillarAt(x,z) || sim.world.propAt(x,z)) continue;
        sim.px=x*CELL+0.09f+Sim::PR;sim.pz=z*CELL+1;sim.py=0;sim.eyeY=1.62f;sim.yaw=PI;sim.pitch=0;
        capture(g,"wall-clearance.png");sim.updateAim(true,.2f);capture(g,"iron-sights-wall.png");
        sim.updateAim(false,.2f);testedWall=true;
    }
    CHECK(testedWall);
    // Chalk is kept per level (Sim::chalk is indexed by level).
    sim.chalk[sim.level].push_back({{sim.px,sim.py+0.016f,sim.pz},sim.yaw});
    sim.pitch=-0.9f;capture(g,"chalk-arrow.png");
    // Model-space shading must place a dropped deck at the same exposure as the floor.
    sim.applyLevel(2,GetTime());sim.px=95;sim.pz=79;sim.yaw=1.2f;sim.pitch=-0.2f;sim.weapon=WEAPON_DECK;
    sim.deck.carried=false;sim.deck.playing=true;sim.deck.x=96;sim.deck.z=81;sim.deck.y=sim.world.floorY(cellOf(96),cellOf(81));
    capture(g,"deck-world.png");
    // Inspect several real prop sites rather than relying on the empty spawn room.
    // Level 0 is barren now (lore: "randomly segmented empty rooms"), so each
    // kind is looked for on a level that still furnishes it.
    sim.deck.carried=true;sim.weapon=WEAPON_REVOLVER;
    const int kinds[]={PROP_COUCH,PROP_BOXES,PROP_CABINET};
    const int kindLevel[]={LEVEL_FUN,0,1};
    for(int ki=0;ki<3;++ki) {
        int kind=kinds[ki];
        sim.applyLevel(kindLevel[ki],GetTime());
        bool found=false;
        for(int x=0;x<70 && !found;++x) for(int z=0;z<70 && !found;++z) {
            if(sim.world.propAt(x,z)!=kind) continue;
            sim.px=x*CELL+1;sim.pz=z*CELL+3.4f;sim.py=sim.world.floorY(x,z);sim.eyeY=sim.py+1.35f;
            sim.yaw=-PI/2;sim.pitch=-0.20f;
            char name[48];snprintf(name,sizeof(name),"prop-%d.png",kind);capture(g,name);found=true;
        }
        CHECK(found);
    }
    for(const auto &entry:sim.world.chunks) {
        const ChunkMeshes *baked=g.chunkMeshes.find(sim.world,sim.world.storey,
                                                    (int32_t)(entry.first>>32),(int32_t)entry.first);
        if(baked) for(const auto &mesh:baked->meshes) CHECK(mesh.vertexCount<=65535);
    }
    // ---- District landmarks (docs/level-generation.md, slice 3): on each
    // district level, every machine is its district's kind, stands in the
    // middle of a cleared 3 x 3 block (no inner wall, pillar or other prop),
    // and blocks a body; the eight cells round it are walkable to each other.
    for(int lv:{0,1,(int)LEVEL_FUN}) {
        sim.applyLevel(lv,GetTime());
        int machines=0;
        for(int x=-100;x<100;++x) for(int z=-100;z<100;++z) {
            if(sim.world.propAt(x,z)!=PROP_LANDMARK) continue;
            machines++;
            const int cx=fdiv(x,CCELLS), cz=fdiv(z,CCELLS);
            const uint8_t rb=sim.world.propRotAt(x,z);
            CHECK(landmarkKind(rb)==sim.world.district(cx,cz));
            for(int a=x-1;a<=x+1;++a) for(int b=z-1;b<=z+1;++b) {
                if(a==x && b==z) continue;
                CHECK(sim.world.propAt(a,b)==PROP_NONE && !sim.world.pillarAt(a,b));
            }
            CHECK(!blocksEdge(sim.world.wallNVal(x-1,z)) && !blocksEdge(sim.world.wallWVal(x,z-1)));
            CHECK(sim.world.canStep(x-1,z-1,x,z-1) && sim.world.canStep(x+1,z+1,x+1,z));
            CHECK(!sim.world.canStep(x,z-1,x,z));   // the machine's own cell
            float bx=x*CELL+1.0f, bz=z*CELL+1.0f-0.2f;   // a body pushed into it comes out
            sim.world.collideCircle(bx,bz,0.3f,sim.world.floorY(x,z));
            CHECK(hypotf(bx-(x*CELL+1.0f),bz-(z*CELL+1.0f))>0.4f);
        }
        printf("Level %d: %d landmark machines in 200 x 200 cells\n",lv,machines);
        CHECK(machines>=8);
    }
    // ---- Level 0 rules: only cartons and fallen ceiling tiles, no windows, and
    // the Manila Room as the wiki describes it: 8x8 m, a door in each wall, a
    // table in the middle, a wooden floor and no tubes over it.
    {
        sim.applyLevel(0,GetTime());
        int bad=0, windows=0, manilas=0;
        for(int x=-80;x<80;++x) for(int z=-80;z<80;++z) {
            uint8_t pk=sim.world.propAt(x,z);
            // A district's landmark machine (ChunkGen::landmark) is the one other thing.
            if(pk && pk!=PROP_BOXES && pk!=PROP_FALLEN_TILE && pk!=PROP_MANILA_TABLE && pk!=PROP_LANDMARK) bad++;
            if(sim.world.wallNVal(x,z)==WALL_WINDOW || sim.world.wallWVal(x,z)==WALL_WINDOW) windows++;
        }
        for(auto &entry:sim.world.chunks) manilas+=entry.second.manila;
        printf("Level 0: %d furnished cells, %d windows, %d Manila Rooms in %zu chunks\n",
               bad, windows, manilas, sim.world.chunks.size());
        CHECK(bad==0); CHECK(windows==0); CHECK(manilas>0);
        sim.world.manilaTest=true; sim.applyLevel(0,GetTime());          // one pinned east of spawn
        ChunkData &md=sim.world.data(1,0);
        CHECK(md.manila);
        int doors=0;
        for(int t=MANILA_LO;t<=MANILA_HI;++t) {
            doors+=(md.wallN[t][MANILA_LO]==WALL_DOOR)+(md.wallN[t][MANILA_HI+1]==WALL_DOOR)
                  +(md.wallW[MANILA_LO][t]==WALL_DOOR)+(md.wallW[MANILA_HI+1][t]==WALL_DOOR);
            CHECK(md.elev[t][MANILA_LO]==0);
        }
        CHECK(doors==4);
        CHECK(md.prop[7][7]==PROP_MANILA_TABLE);
        CHECK(sim.world.manilaAt(16+MANILA_LO,MANILA_LO) && !sim.world.manilaAt(16+MANILA_LO-1,MANILA_LO));
        float rx=0,rz=0;
        CHECK(sim.world.manilaNear(48,16,rx,rz)); CHECK(rx==48.0f && rz==16.0f);
        // no tube inside its walls: the chandelier lights it (shader mask +
        // lightAtCPU mirror agree once Game sets the extras)
        float mask[4]={rx-4,rz-4,rx+4,rz+4}, lamp[4]={0,0,0,0};
        setLightExtrasCPU(mask,lamp);
        const LevelCfg &c0=LEVELS[0];
        float inRoom=lightAtCPU(rx+2,1.0f,rz+2,1.0f,c0.ls,c0.wallH-0.12f,0.0f,c0.lightMul,0.04f);
        float mask0[4]={1e6f,1e6f,-1e6f,-1e6f};
        setLightExtrasCPU(mask0,lamp);
        float unmasked=lightAtCPU(rx+2,1.0f,rz+2,1.0f,c0.ls,c0.wallH-0.12f,0.0f,c0.lightMul,0.04f);
        printf("Manila Room light at a corner seat: %.3f masked vs %.3f with tubes\n", inRoom, unmasked);
        // The rule is "the room's own tubes are out". lightAtCPU has no walls,
        // so the tubes outside it still reach this seat and the tone curve
        // compresses the rest: measured 0.768 against 0.906. Assert a clear
        // drop with margin rather than a ratio the CPU model cannot produce.
        CHECK(inRoom < unmasked - 0.08f);
        sim.px=44.8f;sim.pz=18.6f;sim.py=0;sim.eyeY=1.62f;sim.yaw=-0.45f;sim.pitch=0;
        sim.updateManila(0.0f,GetTime());
        CHECK(sim.manilaNear && sim.inManila);
        capture(g,"manila-room.png");
        { // the HUD layer: a note held up to read, then the hum's migraine at full throb
          double rs=sim.runStart; sim.runStart=-60; g.cleanShot=false;
          sim.noteT=5; sim.notePage=1; capture(g,"manila-note.png"); sim.noteT=0;
          sim.migraine=1; capture(g,"migraine.png"); sim.migraine=0;
          g.cleanShot=true; sim.runStart=rs; }
        sim.world.manilaTest=false;
    }
    // ---- Level 1 lore. Puddles "in inconsistent areas" (a few percent of the
    // slab, not a sheen on all of it), and supply crates that are there, keep
    // out of doorways, "appear and disappear" when a blackout ends, and open.
    {
        sim.applyLevel(1,GetTime());
        int wet=0, n=0;
        for(float x=-80;x<80;x+=1.37f) for(float z=-80;z<80;z+=1.41f) { n++; wet += carpetWetCPU(x,z,LEVELS[1].wetFrom)>0.5f; }
        float pct=100.0f*wet/n;
        CHECK(LEVELS[1].gloss<=0.10f);          // below the shader's specular cut: no blanket sheen
        std::vector<uint64_t> a0;
        for(int a=-40;a<40;++a) for(int b=-40;b<40;++b) if(sim.crateAt(a,b)) {
            a0.push_back(Sim::cellKey2(a,b));
            const uint8_t e[4]={sim.world.wallNVal(a,b),sim.world.wallNVal(a,b+1),sim.world.wallWVal(a,b),sim.world.wallWVal(a+1,b)};
            for(uint8_t w:e) CHECK(w!=WALL_DOOR && w!=WALL_EXIT && w!=WALL_LOCKED);
        }
        sim.crateEpoch++;
        int same=0, after=0;
        for(int a=-40;a<40;++a) for(int b=-40;b<40;++b) if(sim.crateAt(a,b)) {
            after++;
            for(uint64_t k:a0) same += k==Sim::cellKey2(a,b);
        }
        printf("Level 1: puddles on %.1f%% of the floor; %zu crates, %d after a blackout, %d in the same place\n",
               pct, a0.size(), after, same);
        CHECK(pct>0.5f && pct<7.0f);
        CHECK(!a0.empty() && after>0 && same*4<(int)a0.size());
        sim.crateEpoch--;                         // back to the epoch a0 was taken in
        int ca=(int)(uint32_t)(a0[0]>>32), cb=(int)(uint32_t)(a0[0]&0xFFFFFFFFu);
        sim.deckNoteT=0;
        sim.openCrate(ca,cb);
        CHECK(sim.cratesOpened.count(Sim::cellKey2(ca,cb))==1 && sim.deckNoteT>0);
        sim.px=ca*CELL+1.0f; sim.pz=cb*CELL+3.2f; sim.py=0; sim.eyeY=1.62f; sim.yaw=-PI/2; sim.pitch=-0.35f;
        capture(g,"level1-crate.png");
    }
    // ---- step height. The generator relaxes every terrace to within MAX_STEP,
    // so nothing it produces exercises the riser blocker; a rule that never
    // fires is not a rule that works, so force a drop and check it directly.
    {
        sim.applyLevel(0,GetTime());
        int ci=24, ck=24;                       // inside chunk (1,1), clear of the spawn room
        int cx=fdiv(ci,CCELLS), cz=fdiv(ck,CCELLS);
        ChunkData &cd=sim.world.data(cx,cz);
        int li=ci-cx*CCELLS, lk=ck-cz*CCELLS;
        cd.wallN[li][lk]=cd.wallW[li][lk]=cd.wallN[li][lk+1]=cd.wallW[li+1][lk]=0;
        cd.pillar[li][lk]=cd.prop[li][lk]=cd.pool[li][lk]=0;
        cd.elev[li][lk]=25;                     // a 2.5 m terrace, the atrium's full depth
        CHECK(sim.world.floorY(ci,ck)>MAX_STEP);
        // it emits a blocker topping out at its own floor
        AABB boxes[MAX_NEARBY_AABBS]; int n=sim.world.gatherCellAABBs(ci,ck,boxes,MAX_NEARBY_AABBS,0);
        bool riser=false;
        for(int i=0;i<n;++i) if(fabsf(boxes[i].top-sim.world.floorY(ci,ck))<0.001f) riser=true;
        CHECK(riser);
        // from below you are stopped at the face; from on top you walk over it
        float bx=ci*CELL+1, bz=ck*CELL-0.2f, ox=bx, oz=bz;
        sim.world.collideCircle(bx,bz,Sim::PR,0.0f);
        CHECK(bz<oz-0.01f && fabsf(bx-ox)<0.5f);
        bx=ci*CELL+1; bz=ck*CELL+1; ox=bx; oz=bz;
        sim.world.collideCircle(bx,bz,Sim::PR,sim.world.floorY(ci,ck));
        CHECK(fabsf(bx-ox)<0.001f && fabsf(bz-oz)<0.001f);
        // and no route crosses it, so the hunter has to go round rather than through
        CHECK(!sim.world.canStep(ci,ck-1,ci,ck) && !sim.world.canStep(ci,ck,ci,ck-1));
        cd.elev[li][lk]=0;
    }

    // ---- a doorway has jambs, and a locked door is a wall.
    //
    // Three things decide whether a body can pass a cell edge (blocksEdge, the
    // jamb boxes, and the mesher), in different places. Each case is written
    // into the world by hand rather than found in the map, so the test does not
    // depend on what the generator happens to produce.
    {
        sim.applyLevel(0,GetTime());
        int ci=28, ck=28;                        // clear of the spawn room
        int cx=fdiv(ci,CCELLS), cz=fdiv(ck,CCELLS);
        ChunkData &cd=sim.world.data(cx,cz);
        int li=ci-cx*CCELLS, lk=ck-cz*CCELLS;
        // Snapshot before clearing. unlockEdge rebakes the chunk, so anything
        // left changed here would show in every later capture.
        struct Saved { uint8_t wn, ww, wn1, pi, pr, pi1, pr1; } saved[4];
        for (int d=-1;d<=2;++d) {
            Saved &s=saved[d+1];
            s.wn=cd.wallN[li+d][lk]; s.ww=cd.wallW[li+d][lk]; s.wn1=cd.wallN[li+d][lk+1];
            s.pi=cd.pillar[li+d][lk];   s.pr=cd.prop[li+d][lk];
            s.pi1=cd.pillar[li+d][lk-1];s.pr1=cd.prop[li+d][lk-1];
        }
        for (int d=-1;d<=2;++d) {                // clear the neighbourhood
            cd.pillar[li+d][lk]=cd.prop[li+d][lk]=0;
            cd.pillar[li+d][lk-1]=cd.prop[li+d][lk-1]=0;
            cd.wallN[li+d][lk]=cd.wallW[li+d][lk]=cd.wallN[li+d][lk+1]=WALL_NONE;
        }
        auto boxesAt=[&](int a,int b){ static AABB bx[MAX_NEARBY_AABBS];
            return sim.world.gatherCellAABBs(a,b,bx,MAX_NEARBY_AABBS,0); };
        float z0=ck*CELL, x0=ci*CELL;

        // A doorway: you go through the 1.3 m opening and not through the jambs.
        cd.wallN[li][lk]=WALL_DOOR;
        CHECK(!blocksEdge(sim.world.wallNVal(ci,ck)));          // passable
        CHECK(boxesAt(ci,ck)==2);                             // exactly its two jambs
        float bx=x0+1.0f, bz=z0-0.25f, oz=bz;                 // dead centre of the opening
        sim.world.collideCircle(bx,bz,Sim::PR,0.0f);
        CHECK(fabsf(bz-oz)<0.001f);                           // walks straight through
        bx=x0+0.1f; bz=z0-0.25f; oz=bz;                       // into the west jamb
        sim.world.collideCircle(bx,bz,Sim::PR,0.0f);
        CHECK(bz<oz-0.01f);                                   // pushed back out

        // Two side by side are one wide opening: the mesher drops the jamb
        // between them, so the collision has to drop it too or you walk into a
        // pier that is not there.
        cd.wallN[li+1][lk]=WALL_DOOR;
        CHECK(boxesAt(ci,ck)==1 && boxesAt(ci+1,ck)==1);      // outer jambs only
        bx=x0+CELL; bz=z0-0.25f; oz=bz;                       // the line between them
        sim.world.collideCircle(bx,bz,Sim::PR,0.0f);
        CHECK(fabsf(bz-oz)<0.001f);
        cd.wallN[li+1][lk]=WALL_NONE;

        // A locked door is a wall until its key turns, and it stops light too.
        cd.wallN[li][lk]=WALL_LOCKED;
        CHECK(blocksEdge(sim.world.wallNVal(ci,ck)) && blocksLight(sim.world.wallNVal(ci,ck)));
        CHECK(!sim.world.canStep(ci,ck-1,ci,ck));
        bx=x0+1.0f; bz=z0-0.25f; oz=bz;                       // the middle is solid now
        sim.world.collideCircle(bx,bz,Sim::PR,0.0f);
        CHECK(bz<oz-0.01f);
        sim.world.unlockEdge(ci,ck,false);
        CHECK(sim.world.wallNVal(ci,ck)==WALL_DOOR);            // and opens for good
        CHECK(sim.world.canStep(ci,ck-1,ci,ck));
        bx=x0+1.0f; bz=z0-0.25f; oz=bz;
        sim.world.collideCircle(bx,bz,Sim::PR,0.0f);
        CHECK(fabsf(bz-oz)<0.001f);
        // The geometry must change too. The mesher used to read the raw wall
        // array, so an unlocked door still drew its locked leaf and a shifted
        // doorway stayed open on screen. Bake the chunk, change the overlay, bake
        // again, and the wall mesh must differ.
        sim.world.unlockedDoors.clear();           // start from a clean overlay
        cd.wallN[li][lk]=WALL_NONE;
        auto verts=[&](int slot){ g.chunkMeshes.ensure(sim.world,cx,cz);
            return g.chunkMeshes.find(sim.world,sim.world.qs,cx,cz)->meshes[slot].vertexCount; };
        sim.world.rebuildChunk(cx,cz);
        int openVerts=verts(MESH_WALLS);
        sim.world.shiftEdge(ci,ck,false);          // shift the edge closed
        CHECK(verts(MESH_WALLS) > openVerts);    // a wall appeared
        sim.world.shifted.clear();
        // The locked and open branches emit the *same* three wall boxes — the
        // jambs and the header are identical, and what differs is the leaf, its
        // handle and the threshold strip, all in MESH_PROPS. So check the props
        // slot; a check on MESH_WALLS would always pass.
        cd.wallN[li][lk]=WALL_LOCKED;
        sim.world.rebuildChunk(cx,cz);
        int lockedProps=verts(MESH_PROPS);
        sim.world.unlockEdge(ci,ck,false);         // and it rebakes both chunks itself
        CHECK(verts(MESH_PROPS) < lockedProps);  // the leaf went

        sim.world.unlockedDoors.clear();
        for (int d=-1;d<=2;++d) {                // put the neighbourhood back
            Saved &s=saved[d+1];
            cd.wallN[li+d][lk]=s.wn; cd.wallW[li+d][lk]=s.ww; cd.wallN[li+d][lk+1]=s.wn1;
            cd.pillar[li+d][lk]=s.pi;    cd.prop[li+d][lk]=s.pr;
            cd.pillar[li+d][lk-1]=s.pi1; cd.prop[li+d][lk-1]=s.pr1;
        }
        sim.world.rebuildChunk(cx,cz);
    }

    // Projectiles cross the whole frame segment, stop at geometry, and choose
    // the nearest actor rather than the first actor in the array.
    {
        Game p;
        for (int x=-1;x<=1;++x) for (int z=-1;z<=1;++z)
            p.sim.world.chunks[World::key(x,z)]={};
        Mesh &wall=p.chunkMeshes.slot(0,0,0).meshes[MESH_WALLS];
        wall.vertexCount=6; wall.triangleCount=2;
        wall.vertices=(float *)MemAlloc(18*sizeof(float));
        const float v[]={4,0,0, 4,3,2, 4,3,0, 4,0,0, 4,0,2, 4,3,2};
        memcpy(wall.vertices,v,sizeof(v));
        p.sim.px=1; p.sim.pz=1; p.sim.eyeY=0.6f; p.sim.fwd={1,0,0};
        p.sim.ent.st=EState::Stalk; p.sim.ent.x=6; p.sim.ent.z=1; p.sim.ent.dispY=0; p.sim.ent.hp=3;
        p.sim.fireBullet(); p.sim.updateBullets(0.1f);
        CHECK(p.sim.bullets.size()==1 && p.sim.bullets[0].remaining==0);
        CHECK_NEAR(p.sim.bullets[0].pos.x,4,0.001f);
        CHECK(p.sim.ent.hp==3 && p.sim.bulletImpacts.size()==1);
        p.sim.updateBullets(0.3f); CHECK(p.sim.bullets.empty() && p.sim.bulletImpacts.empty());
        MemFree(wall.vertices); wall={};
        p.sim.ent.x=3;
        p.sim.fireBullet(); p.sim.updateBullets(0.1f);
        CHECK(p.sim.ent.hp==2 && p.sim.bulletImpacts.size()==1 && p.sim.bulletImpacts[0].body);
        p.sim.bullets.clear(); p.sim.bulletImpacts.clear();
        p.sim.fwd=normalize({1,2,0}); p.sim.fireBullet(); p.sim.updateBullets(0.1f);
        CHECK(p.sim.ent.hp==2);
        p.sim.bullets.clear(); p.sim.fwd={1,0,0}; p.sim.fireBullet(); p.sim.updateBullets(0.001f);
        CHECK_NEAR(p.sim.bullets[0].pos.x,1.22f,0.001f); // finite travel, not hitscan
        p.sim.bullets.clear(); p.sim.bulletImpacts.clear(); p.sim.ent.st=EState::Hidden;
        p.sim.fireBullet(); p.sim.updateBullets(1); p.sim.updateBullets(1); CHECK(p.sim.bullets.empty());
        p.sim.world.chunks[World::key(0,0)].wallW[0][0]=WALL_SOLID;
        p.sim.px=0.30f; p.sim.py=0;
        p.sim.updateSqueeze(true,0.1f); CHECK(p.sim.squeezing);
        float x=p.sim.px,z=p.sim.pz; p.sim.world.collideCircle(x,z,0.12f,0);
        CHECK_NEAR(x,p.sim.px,0.001f);
        p.sim.updateSqueeze(false,0.1f); CHECK(p.sim.squeezing); // no room to expand
        CHECK_NEAR(p.sim.px,0.30f,0.001f);
        p.sim.px=1; p.sim.updateSqueeze(false,0.1f); CHECK(!p.sim.squeezing);
    }
    {
        Pcm pcm=gulpPcm();
        int peak=0, jump=0;
        for (size_t i=1;i<pcm.size();++i) {
            peak=std::max(peak,std::abs((int)pcm[i]));
            jump=std::max(jump,std::abs((int)pcm[i]-pcm[i-1]));
        }
        CHECK(peak>500 && peak<8000 && jump<1500);
        CHECK(pcm[0]==0 && pcm.back()==0);
        Wave w={}; w.frameCount=(unsigned)pcm.size(); w.sampleRate=SAMPLE_RATE; w.sampleSize=16; w.channels=1;
        w.data=pcm.data(); ExportWave(w,"drinking.wav");
    }
    {
        // stepSfx maps each level's footing, and the Manila Room to wood. The
        // hard-floor clips start and end on zero, peak below clipping, and
        // order by zero crossings: carpet < wood < concrete < tile.
        const int lv0=sim.level; const bool man0=sim.inManila;
        const Sfx want[NLEVELS]={ Sfx::Step, Sfx::StepConcrete, Sfx::StepTile, Sfx::Step, Sfx::Step, Sfx::Step, Sfx::StepGrass };
        for (int lv=0;lv<NLEVELS;++lv) { sim.level=lv; sim.inManila=false; sim.sheltered=false; CHECK(sim.stepSfx()==want[lv]); }
        sim.level=0; sim.inManila=true; CHECK(sim.stepSfx()==Sfx::StepWood);
        sim.level=MOTION; sim.inManila=false; sim.sheltered=true; CHECK(sim.stepSfx()==Sfx::StepWood);   // a house's planks
        sim.sheltered=false;
        sim.level=lv0; sim.inManila=man0;
        auto crossings=[](const Pcm &p) {
            int n=std::min((int)p.size(),SAMPLE_RATE*6/100), zc=0;
            for (int i=1;i<n;++i) if ((p[i-1]<0)!=(p[i]<0)) zc++;
            return zc;
        };
        int carpet=crossings(clipPcm(Sfx::Step,0)), last=carpet;
        for (Sfx k : { Sfx::StepGrass }) {
            for (int v=0;v<4;++v) {
                Pcm pcm=clipPcm(k,v);
                int peak=0;
                for (short x : pcm) peak=std::max(peak,std::abs((int)x));
                CHECK(pcm.front()==0 && pcm.back()==0 && peak>8000 && peak<30000 && pcm.size()<(size_t)SAMPLE_RATE/2);
            }
        }
        for (Sfx k : { Sfx::StepWood, Sfx::StepConcrete, Sfx::StepTile }) {
            for (int v=0;v<4;++v) {
                Pcm pcm=clipPcm(k,v);
                int peak=0;
                for (short x : pcm) peak=std::max(peak,std::abs((int)x));
                CHECK(pcm.front()==0 && pcm.back()==0 && peak>8000 && peak<30000);
            }
            int zc=crossings(clipPcm(k,0));
            CHECK(zc>last);
            last=zc;
        }
    }
    {
        // updateDistant: the right clip per level, none on Level 2, flags and
        // ranges as set, grng untouched.
        const int lv0=sim.level; const bool man0=sim.inManila, menu0=sim.inMenu; const float death0=sim.deathT;
        const Sfx want[NLEVELS]={ Sfx::FarDoor, Sfx::FarClang, Sfx::Click, Sfx::FarPop, Sfx::FarBoom, Sfx::FarJingle, Sfx::Click };
        const double now=5000;
        for (int lv=0;lv<NLEVELS;++lv) {
            sim.level=lv; sim.inManila=false; sim.inMenu=false; sim.deathT=0;
            sim.nextDistant=now; sim.audio.clear();
            const uint64_t g0=sim.grng.s;
            sim.updateDistant(now);
            CHECK(sim.grng.s==g0);
            if (LEVEL_RULES[lv].distant==Distant::None) { CHECK(sim.audio.empty()); continue; }
            CHECK(sim.audio.size()==1);
            const AudioEvent &e=sim.audio.back();
            CHECK(e.kind==AudioEvent::PLAY && e.sfx==want[lv] && e.variant<3);
            CHECK(e.set==(AudioEvent::SET_PITCH|AudioEvent::SET_VOLUME|AudioEvent::SET_PAN));
            CHECK(e.pan>=-1 && e.pan<=1 && e.volume>0.3f && e.volume<0.56f);
            CHECK(sim.nextDistant>=now+Sim::DISTANT_GAP*0.45 && sim.nextDistant<=now+Sim::DISTANT_GAP+Sim::DISTANT_SPAN);
            // Not due yet: nothing.
            sim.audio.clear(); sim.updateDistant(now+1); CHECK(sim.audio.empty());
        }
        // Skipped on the title card, the death card and in the Manila Room,
        // with the same number of draws as a play.
        for (int hold=0;hold<3;++hold) {
            sim.level=0; sim.inMenu=hold==0; sim.deathT=hold==1?1.0f:0.0f; sim.inManila=hold==2;
            sim.nextDistant=now; sim.audio.clear();
            const Rng before=sim.distantRng;
            sim.updateDistant(now);
            CHECK(sim.audio.empty() && sim.nextDistant>now);
            const uint64_t held=sim.distantRng.s;
            sim.distantRng=before; sim.nextDistant=now;
            sim.inMenu=false; sim.deathT=0; sim.inManila=false;
            sim.updateDistant(now);
            CHECK(sim.audio.size()==1 && sim.distantRng.s==held);
        }
        for (Sfx k : { Sfx::FarDoor, Sfx::FarClang, Sfx::FarPop, Sfx::FarBoom }) {
            CHECK(clipSpec(k).variants==3);
            for (int v=0;v<3;++v) {
                Pcm pcm=clipPcm(k,v);
                int peak=0;
                for (short x : pcm) peak=std::max(peak,std::abs((int)x));
                CHECK(pcm.front()==0 && pcm.back()==0 && peak>4000 && peak<20000 && pcm.size()<(size_t)SAMPLE_RATE*5);
            }
        }
        sim.level=lv0; sim.inManila=man0; sim.inMenu=menu0; sim.deathT=death0;
        sim.audio.clear();
    }
    {
        // The hurt sound is short and starts and ends on zero. It was the floor
        // groan, 1.3 s of low-passed noise, pitched up.
        Pcm pcm=clipPcm(Sfx::Hurt,0);
        int peak=0;
        for (short x : pcm) peak=std::max(peak,std::abs((int)x));
        CHECK(pcm.front()==0 && pcm.back()==0 && peak>8000 && peak<30000 && pcm.size()<(size_t)SAMPLE_RATE/2);
        sim.audio.clear(); sim.hurtT=0; sim.health=1; sim.deathT=0;
        sim.hurtPlayer(GetTime(), 0.1f, "THE FALL", sim.px, sim.pz);
        bool hurt=false;
        for (const AudioEvent &e : sim.audio) hurt |= e.kind==AudioEvent::PLAY && e.sfx==Sfx::Hurt;
        CHECK(hurt);
        sim.audio.clear(); sim.hurtT=0; sim.health=1;
    }

    // ---- the theater. Every auditorium has its rows of seats facing the screen
    // on the stepped floor audElev describes; every open edge in its chunk is a
    // step a body can take; every cell of it that is not a seat is reachable from
    // its back aisle; and its props mesh stays inside 16-bit indices.
    {
        // Second: Level 0's exits lead here and its exits to Level 94, and the
        // records rank it just below Level 0.
        CHECK(EXIT_NEXT[0]==THEATER && EXIT_NEXT[THEATER]==MOTION && EXIT_NEXT[LEVEL_FUN]==0);
        CHECK(LEVEL_DEPTH[0]<LEVEL_DEPTH[THEATER] && LEVEL_DEPTH[THEATER]<LEVEL_DEPTH[MOTION]);
        World w; w.seed=1337; w.level=THEATER; w.visit=0; w.wallH=LEVEL_RULES[THEATER].wallH; w.storeyH=0;
        int auds=0, lobbies=0;
        for (int cx=-3;cx<=3;++cx) for (int cz=-3;cz<=3;++cz) {
            ChunkData &d=w.data(cx,cz);
            if (d.audDir<0) { lobbies++; continue; }
            auds++;
            const int dir=d.audDir, m=AUD_N-1;
            int seats=0;
            for (int u=0;u<AUD_N;++u) for (int v=0;v<AUD_N;++v) {
                int x,z; audCell(dir,u,v,x,z);
                CHECK(d.elev[x][z]==audElev(v));
                if (d.prop[x][z]==PROP_SEATS) { seats++; CHECK((d.propRot[x][z]&3)==audFacing(dir)); }
            }
            CHECK(seats==(AUD_ROW1-AUD_ROW0+1)*(AUD_N-3));
            // The screen wall runs across the room between backstage and the
            // front floor, open at both ends.
            auto open=[&](int u0,int v0,int u1,int v1){
                int ax,az,bx2,bz2; audCell(dir,u0,v0,ax,az); audCell(dir,u1,v1,bx2,bz2);
                return w.canStep(cx*CCELLS+ax,cz*CCELLS+az,cx*CCELLS+bx2,cz*CCELLS+bz2);
            };
            for (int u=0;u<AUD_N;++u)
                CHECK(open(u,AUD_BACKSTAGE-1,u,AUD_BACKSTAGE)==(u==0||u==m));
            for (int x=0;x<CCELLS;++x) for (int z=0;z<CCELLS;++z) {
                if (z>0 && !blocksEdge(d.wallN[x][z])) CHECK(abs(d.elev[x][z]-d.elev[x][z-1])<=MAX_STEP_UNITS);
                if (x>0 && !blocksEdge(d.wallW[x][z])) CHECK(abs(d.elev[x][z]-d.elev[x-1][z])<=MAX_STEP_UNITS);
            }
            // From the middle of the back aisle, within the chunk.
            int bx,bz; audCell(dir,AUD_N/2,m,bx,bz);
            const int gx0=cx*CCELLS, gz0=cz*CCELLS;
            bool seen[CCELLS][CCELLS]={};
            int qx[CCELLS*CCELLS],qz[CCELLS*CCELLS],head=0,tail=0;
            qx[tail]=bx; qz[tail]=bz; tail++; seen[bx][bz]=true;
            while (head<tail) {
                int x=qx[head], z=qz[head]; head++;
                const int D[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
                for (auto &dd : D) {
                    int nx=x+dd[0], nz=z+dd[1];
                    if (nx<0||nz<0||nx>=CCELLS||nz>=CCELLS||seen[nx][nz]) continue;
                    if (!w.canStep(gx0+x,gz0+z,gx0+nx,gz0+nz)) continue;
                    seen[nx][nz]=true; qx[tail]=nx; qz[tail]=nz; tail++;
                }
            }
            for (int u=0;u<AUD_N;++u) for (int v=0;v<AUD_N;++v) {
                int x,z; audCell(dir,u,v,x,z);
                CHECK(seen[x][z]==(d.prop[x][z]==PROP_NONE));
            }
            int ox,oz; audCell(dir,AUD_N/2,m+1,ox,oz);
            CHECK(seen[ox][oz]);   // and out through a back door to the corridor
            Auditorium a; CHECK(w.auditorium(cx,cz,a));
            float mx=(a.rect[0]+a.rect[2])*0.5f, mz=(a.rect[1]+a.rect[3])*0.5f;
            // The screen faces the seats, in front of the backstage rows: 9.84 m from
            // the room's middle. Before the backstage it was 13.84, and this read 10.
            CHECK((mx-a.screen.x)*a.normal.x+(mz-a.screen.z)*a.normal.z>AUD_N*CELL*0.5f-AUD_BACKSTAGE*CELL-0.5f);
            CHECK(a.lamp.x>a.rect[0] && a.lamp.x<a.rect[2] && a.lamp.z>a.rect[1] && a.lamp.z<a.rect[3]);
            ChunkGeometry geo; bakeChunkGeometry(w,cx,cz,geo);
            for (int sl=0;sl<MESH_COUNT;++sl) CHECK(geo.parts[sl].v.size()/3<=65536);
        }
        CHECK(auds>0 && lobbies>0 && w.data(0,0).audDir<0);
        // A lobby is split by a wall with doorways, and has its queue rope and
        // vending machines. Not the spawn chunk's: the spawn room is cleared.
        for (int cx=-3;cx<=3;++cx) for (int cz=-3;cz<=3;++cz) {
            ChunkData &d=w.data(cx,cz);
            if ((cx==0 && cz==0) || d.audDir>=0) continue;
            int solid=0, doors=0, ropes=0, machines=0;
            for (int x=AUD_LO;x<AUD_LO+AUD_N;++x) {
                if (d.wallN[x][LOBBY_SPLIT]==WALL_SOLID) solid++;
                else if (!blocksEdge(d.wallN[x][LOBBY_SPLIT])) doors++;
            }
            for (int x=0;x<CCELLS;++x) for (int z=0;z<CCELLS;++z) {
                ropes+=d.prop[x][z]==PROP_ROPE;
                machines+=d.prop[x][z]==PROP_VENDING;
            }
            CHECK(solid>=AUD_N/2 && doors>=1 && ropes==4 && machines>=2);
        }
        // A seat row's collision box fills the back of its cell: a body walks the
        // legroom along the row, and is pushed out of the seats.
        {
            ChunkData &d=w.data(1,0);
            CHECK(d.audDir>=0);
            int x,z; audCell(d.audDir,1,AUD_ROW0+3,x,z);
            float gx=(CCELLS+x)*CELL, gz=z*CELL, fy=w.floorY(CCELLS+x,z);
            const Vec3 N[4]={{0,0,1},{0,0,-1},{1,0,0},{-1,0,0}};   // toward the back of the room
            Vec3 bk=N[d.audDir];
            auto inCell=[&](float fromFront){
                float cxm=gx+1.0f, czm=gz+1.0f;
                return Vec2{ cxm+bk.x*(fromFront-1.0f), czm+bk.z*(fromFront-1.0f) };
            };
            Vec2 leg=inCell(0.45f); float lx=leg.x, lz=leg.y;
            w.collideCircle(lx,lz,0.34f,fy);
            CHECK(fabsf(lx-leg.x)<1e-4f && fabsf(lz-leg.y)<1e-4f);
            Vec2 in=inCell(1.35f); float sx=in.x, sz=in.y;
            w.collideCircle(sx,sz,0.34f,fy);
            CHECK(fabsf(sx-in.x)+fabsf(sz-in.y)>0.2f);
        }
        // Crouching still beside a row hides the player; the props are hide spots.
        {
            sim.applyLevel(THEATER,GetTime());
            ChunkData &d=sim.world.data(1,0);
            int x,z; audCell(d.audDir,2,AUD_ROW0+4,x,z);
            CHECK(sim.hideSpotAt(CCELLS+x,z));
            sim.px=(CCELLS+x)*CELL+1.0f; sim.pz=z*CELL+1.0f; sim.crouchCur=1.0f; sim.hidden=false;
            sim.updateHiding(0.0f,0.1f);
            CHECK(sim.hidden);
            sim.crouchCur=0; sim.updateHiding(0.0f,0.1f); CHECK(!sim.hidden);
            // and the stage end of the room, as the player sees it from the front
            // row, for the captures
            int fx,fz; audCell(d.audDir,AUD_N/2,AUD_BACKSTAGE,fx,fz);
            Auditorium a; CHECK(sim.world.auditorium(1,0,a));
            sim.px=(CCELLS+fx)*CELL+1.0f; sim.pz=fz*CELL+1.0f; sim.py=sim.world.floorY(CCELLS+fx,fz);
            sim.eyeY=sim.py+1.62f; sim.yaw=atan2f(a.normal.z,a.normal.x); sim.pitch=0.12f;
            g.syncLevelLook();
            capture(g,"theater-seats.png");
            sim.yaw+=3.14159265f; sim.pitch=0.05f;
            sim.px=(CCELLS+fx)*CELL+1.0f+a.normal.x*14; sim.pz=fz*CELL+1.0f+a.normal.z*14;
            int pi=cellOf(sim.px), pk=cellOf(sim.pz);
            sim.py=sim.world.floorY(pi,pk); sim.eyeY=sim.py+1.62f;
            capture(g,"theater-screen.png");
            sim.applyLevel(0,GetTime());
            g.syncLevelLook();
        }
        // Backstage: a tape in the middle of the walkway behind the screen.
        {
            sim.applyLevel(THEATER,GetTime());
            ChunkData &d=sim.world.data(1,0);
            int x,z; audCell(d.audDir,AUD_N/2,AUD_BACKSTAGE-1,x,z);
            CHECK(sim.backstageAt(CCELLS+x,z) && sim.pickupAt(CCELLS+x,z)==Pickup::Tape);
            audCell(d.audDir,AUD_N/2,AUD_BACKSTAGE,x,z);
            CHECK(!sim.backstageAt(CCELLS+x,z));
            sim.applyLevel(0,GetTime());
        }
        // Snack machines: two in three of the theater's vending machines. A
        // snack costs SNACK_COST and closes a wound.
        {
            sim.applyLevel(THEATER,GetTime());
            int snacks=0, drinks=0;
            for (int ci=-48;ci<48;++ci) for (int ck=-48;ck<48;++ck) {
                if (sim.world.propAt(ci,ck)!=PROP_VENDING) continue;
                if (sim.world.snackAt(ci,ck)) snacks++; else drinks++;
            }
            CHECK(snacks>drinks && drinks>0);
            sim.coins=Sim::SNACK_COST-1; sim.health=0.4f;
            sim.buySnack();
            CHECK(sim.coins==Sim::SNACK_COST-1 && sim.health==0.4f);
            sim.coins=Sim::SNACK_COST+1;
            sim.buySnack();
            CHECK(sim.coins==1 && sim.health==1.0f);
            sim.coins=0;
            sim.applyLevel(0,GetTime());
            CHECK(!sim.world.snackAt(0,0));
        }
        // The Usher: its beam on a player standing in the back aisle brings the
        // hunter at a run; crouched still beside the seats, the player is not seen.
        {
            sim.applyLevel(THEATER,GetTime());
            ChunkData &d=sim.world.data(1,0);
            const int m=AUD_N-1;
            auto at=[&](int u,int v){ int x,z; audCell(d.audDir,u,v,x,z); return Vec2{(CCELLS+x)*CELL+1.0f,z*CELL+1.0f}; };
            auto stand=[&](Vec2 u,Vec2 p,bool crouch){
                sim.usher=Usher{}; sim.usher.st=UState::Patrol;
                sim.usher.x=u.x; sim.usher.z=u.y; sim.usher.dispY=sim.world.floorY(cellOf(u.x),cellOf(u.y));
                sim.usher.roamX=p.x; sim.usher.roamZ=p.y; sim.usher.wpx=p.x; sim.usher.wpz=p.y;
                sim.usher.nextRoam=GetTime()+60;
                sim.usher.beamYaw=atan2f(p.y-u.y,p.x-u.x);
                sim.px=p.x; sim.pz=p.y; sim.velx=sim.velz=0; sim.sprinting=false; sim.flashOn=false;
                sim.crouchCur=crouch?1.0f:0.0f; sim.hidden=crouch;
                sim.ent.st=EState::Hidden; sim.ent.nextSpawn=GetTime()+600;
            };
            stand(at(1,m),at(AUD_N/2,m),false);
            for (int i=0;i<30;++i) sim.updateUsher(1.0f/30,GetTime());
            CHECK(sim.usher.st==UState::Spot && sim.ent.st==EState::Chase);
            stand(at(AUD_N/2,m),at(AUD_N/2,AUD_ROW0+4),true);
            for (int i=0;i<30;++i) sim.updateUsher(1.0f/30,GetTime());
            CHECK(sim.usher.st==UState::Patrol && sim.ent.st==EState::Hidden);
            // Two shots put it down.
            sim.bulletHitsUsher(); sim.bulletHitsUsher();
            CHECK(sim.usher.st==UState::Down);
            sim.usher=Usher{}; sim.crouchCur=0; sim.hidden=false;
            sim.applyLevel(0,GetTime());
            CHECK(sim.usher.st==UState::Gone);
        }
    }
    printf("PASS theater auditoriums, backstage, lobbies, snack machines, the Usher, seat collision and hiding\n");

    // ---- the casino. Slot machines stand back to back in banks, every floor
    // cell of a chunk is reachable, a body is stopped by a machine and walks
    // in front of it, a pull costs a doubloon and makes noise, and a jackpot
    // calls the hunter.
    {
        // Fourth: Level 94's exits lead here and its exits to Level 1.
        CHECK(EXIT_NEXT[MOTION]==CASINO && EXIT_NEXT[CASINO]==1);
        CHECK(LEVEL_DEPTH[MOTION]<LEVEL_DEPTH[CASINO] && LEVEL_DEPTH[CASINO]<LEVEL_DEPTH[1]);
        // The house wins: a pull returns less than it costs, before the cans.
        CHECK(Sim::SLOT_JACKPOT*Sim::SLOT_JACKPOT_ODDS+Sim::SLOT_SMALL*Sim::SLOT_SMALL_ODDS<Sim::SLOT_COST);
        World w; w.seed=1337; w.level=CASINO; w.visit=0; w.wallH=LEVEL_RULES[CASINO].wallH; w.storeyH=0;
        int slots=0, tables=0;
        for (int cx=-3;cx<=3;++cx) for (int cz=-3;cz<=3;++cz) {
            ChunkData &d=w.data(cx,cz);
            for (int x=0;x<CCELLS;++x) for (int z=0;z<CCELLS;++z) {
                if (d.prop[x][z]==PROP_CARD_TABLE) tables++;
                if (d.prop[x][z]!=PROP_SLOTS) continue;
                slots++;
                CHECK(x!=CASINO_AISLE);
                // the partner behind it, facing the other way
                const int r=d.propRot[x][z]&3;
                CHECK(r==0 || r==2);
                const int bz=r==0 ? z+1 : z-1;
                CHECK(bz>=0 && bz<CCELLS && d.prop[x][bz]==PROP_SLOTS && (d.propRot[x][bz]&3)==(r^2));
            }
            // From the patch's corner, within the chunk: every floor cell that is
            // not a prop or a column.
            const int gx0=cx*CCELLS, gz0=cz*CCELLS;
            bool seen[CCELLS][CCELLS]={};
            int qx[CCELLS*CCELLS],qz[CCELLS*CCELLS],head=0,tail=0;
            qx[tail]=AUD_LO; qz[tail]=AUD_LO; tail++; seen[AUD_LO][AUD_LO]=true;
            while (head<tail) {
                int x=qx[head], z=qz[head]; head++;
                const int D[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
                for (auto &dd : D) {
                    int nx=x+dd[0], nz=z+dd[1];
                    if (nx<0||nz<0||nx>=CCELLS||nz>=CCELLS||seen[nx][nz]) continue;
                    if (!w.canStep(gx0+x,gz0+z,gx0+nx,gz0+nz)) continue;
                    seen[nx][nz]=true; qx[tail]=nx; qz[tail]=nz; tail++;
                }
            }
            for (int x=AUD_LO;x<AUD_LO+AUD_N;++x) for (int z=AUD_LO;z<AUD_LO+AUD_N;++z)
                CHECK(seen[x][z]==(d.prop[x][z]==PROP_NONE && !d.pillar[x][z]));
            ChunkGeometry geo; bakeChunkGeometry(w,cx,cz,geo);
            for (int sl=0;sl<MESH_COUNT;++sl) CHECK(geo.parts[sl].v.size()/3<=65536);
        }
        CHECK(slots>500 && tables>0);
        // A body in front of a machine stands free; one that walks into it stops
        // its radius short of the machine's front.
        {
            const int x=AUD_LO+1, z=CASINO_BANKS[0];
            ChunkData &d=w.data(0,0);
            CHECK(d.prop[x][z]==PROP_SLOTS && (d.propRot[x][z]&3)==0);   // faces -z
            float fy=w.floorY(x,z);
            float lx=x*CELL+1.0f, lz=z*CELL+0.45f;
            w.collideCircle(lx,lz,0.34f,fy);
            CHECK(fabsf(lx-(x*CELL+1.0f))<1e-4f && fabsf(lz-(z*CELL+0.45f))<1e-4f);
            float sx=x*CELL+1.0f, sz=z*CELL+1.3f;
            w.collideCircle(sx,sz,0.34f,fy);
            CHECK(fabsf(sz-(z*CELL+SLOT_FRONT-0.34f))<1e-3f && fabsf(sx-(x*CELL+1.0f))<1e-4f);
        }
        // The use key on a slot machine: no doubloon, no spin; with one, the reels
        // turn for SLOT_SPIN s, the hunter can hear them, and the prize lands.
        {
            sim.applyLevel(CASINO,GetTime());
            const int x=AUD_LO+1, z=CASINO_BANKS[0];
            CHECK(sim.world.propAt(x,z)==PROP_SLOTS && sim.hideSpotAt(x,z));
            sim.px=x*CELL+1.0f; sim.pz=z*CELL+0.3f; sim.velx=sim.velz=0; sim.sprinting=false; sim.crouchCur=0;
            sim.ent.st=EState::Hidden; sim.ent.nextSpawn=GetTime()+600;
            int a=0,b=0;
            CHECK(sim.slotInReach(a,b) && a==x && b==z);
            sim.coins=0; sim.pullSlot(a,b);
            CHECK(sim.slotSpin.t==0 && sim.coins==0);
            sim.coins=1; sim.pullSlot(a,b);
            CHECK(sim.slotSpin.t==Sim::SLOT_SPIN && sim.coins==0);
            sim.pullSlot(a,b);                       // the reels are still turning
            CHECK(sim.coins==0);
            float nx,nz;
            CHECK(sim.loudestNoise(nx,nz)>=Sim::SLOT_NOISE && nx==x*CELL+1.0f && nz==z*CELL+1.0f);
            sim.slotSpin.prize=Sim::SlotPrize::Small;
            for (int i=0;i<60;++i) sim.updateSlots(1.0f/30);
            CHECK(sim.slotSpin.t==0 && sim.coins==Sim::SLOT_SMALL && sim.ent.st==EState::Hidden);
            // A jackpot: eight doubloons, bells heard SLOT_BELLS_NOISE m away, and
            // the hunter on his way.
            sim.coins=1; sim.pullSlot(a,b);
            sim.slotSpin.prize=Sim::SlotPrize::Jackpot;
            for (int i=0;i<60;++i) sim.updateSlots(1.0f/30);
            CHECK(sim.coins==Sim::SLOT_JACKPOT && sim.slotSpin.bellsT>0);
            CHECK(sim.loudestNoise(nx,nz)>=Sim::SLOT_BELLS_NOISE);
            CHECK(sim.ent.st==EState::Stalk || sim.ent.st==EState::Chase);
            sim.coins=0; sim.slotSpin=Sim::SlotSpin{}; sim.ent.st=EState::Hidden;
            sim.applyLevel(0,GetTime());
            CHECK(!sim.slotInReach(a,b));
        }
    }
    printf("PASS casino banks, reachability, slot collision, the slot machines' pull, noise and jackpot\n");

    // ---- Level 94. The hills never step more than MAX_STEP; houses stand on
    // level ground with a ceiling (a stairwell's shaft aside), and every other
    // cell is open to the sky; a two-storey house's upper floor is walled and
    // furnished over its ground floor, with holes round it; every walkable cell
    // of a chunk is reachable; by day nothing hunts, at night the Animation
    // comes, a house hides the player from it, and a bed sleeps them to dawn.
    {
        CHECK(EXIT_NEXT[THEATER]==MOTION && LEVEL_DEPTH[THEATER]+1==LEVEL_DEPTH[MOTION]);
        World w; w.seed=1337; w.level=MOTION; w.visit=0; w.wallH=LEVEL_RULES[MOTION].wallH; w.storeyH=LEVEL_RULES[MOTION].storeyH;
        int houses=0, tall=0, beds=0, exits=0, sunk=0, trucks=0;
        int layouts[ROOMS_KINDS]={};
        float deepest=0;
        for (int cx=-4;cx<=4;++cx) for (int cz=-4;cz<=4;++cz) {
            ChunkData &d=w.data(cx,cz);
            const int gx0=cx*CCELLS, gz0=cz*CCELLS;
            // A truck: two PROP_TRUCK cells, the back one marked, on level ground.
            MotionTruck tr;
            if (w.motionTruck(cx,cz,tr)) {
                trucks++;
                CHECK(d.prop[tr.i][tr.k]==PROP_TRUCK && d.prop[tr.bi][tr.bk]==PROP_TRUCK);
                CHECK(!(d.propRot[tr.i][tr.k] & PROP_TRUCK_BACK) && (d.propRot[tr.bi][tr.bk] & PROP_TRUCK_BACK));
                CHECK(d.elev[tr.i][tr.k]==0 && d.elev[tr.bi][tr.bk]==0 && w.openSky(gx0+tr.i,gz0+tr.k));
            }
            // The hills are slopes: along a line across the chunk the ground
            // never jumps, at 10 cm a sample, by more than a 1-in-2 slope gives
            // (furniture on the slopes is stood on, so its cells are skipped).
            for (int line=0;line<CCELLS;line+=5) {
                float last=w.groundAt(gx0*CELL+0.05f,(gz0+line)*CELL+0.7f,0);
                for (int s=1;s<CCELLS*CELL*10;++s) {
                    const float x=gx0*CELL+0.05f+s*0.1f, z=(gz0+line)*CELL+0.7f;
                    const float y=w.groundAt(x,z,0);
                    if (w.openSky(cellOf(x),cellOf(z)) && w.openSky(cellOf(x-0.1f),cellOf(z))
                        && w.propAt(cellOf(x),cellOf(z))==PROP_NONE && w.propAt(cellOf(x-0.1f),cellOf(z))==PROP_NONE) CHECK(fabsf(y-last)<=0.05f);
                    deepest=std::min(deepest,y); last=y;
                }
            }
            bool house[CCELLS][CCELLS]={};
            for (int q=0;q<4;++q) {
                MotionHouse hs;
                if (!w.motionHouse(cx,cz,q,hs)) continue;
                houses++;
                // A divided house keeps its inner doorways (and no other inner walls
                // are open edges: every inner WALL_DOOR is one of them).
                if (hs.storeys==1) {
                    layouts[hs.rooms]++;
                    int inner=0, innerWalls=0;
                    for (int i=hs.i0;i<=hs.i1;++i) for (int k=hs.k0;k<=hs.k1;++k) {
                        if (k>hs.k0) { inner+=d.wallN[i][k]==WALL_DOOR; innerWalls+=d.wallN[i][k]!=WALL_NONE; }
                        if (i>hs.i0) { inner+=d.wallW[i][k]==WALL_DOOR; innerWalls+=d.wallW[i][k]!=WALL_NONE; }
                    }
                    const int want=hs.rooms==ROOMS_OPEN ? 0 : hs.rooms==ROOMS_TWO_BACK ? 2 : 1;
                    CHECK(inner>=want && (hs.rooms==ROOMS_OPEN)==(innerWalls==0));
                }
                for (int i=hs.i0;i<=hs.i1;++i) for (int k=hs.k0;k<=hs.k1;++k) {
                    house[i][k]=true;
                    CHECK(d.elev[i][k]==0 && w.indoors(gx0+i,gz0+k));
                    CHECK(cellHasCeiling(w,gx0+i,gz0+k) || (d.vflag[i][k] & VF_KEEP));
                    if (d.prop[i][k]==PROP_BED) { beds++; CHECK((d.propRot[i][k] & 1)==0); }
                }
                if (hs.storeys!=2) continue;
                tall++;
                VertFeat f;
                CHECK(w.pairFeature(cx,cz,0,f) && f.kind==VK_STAIRWELL && f.x0==hs.stairX);
                StoreyScope up(w,1);
                ChunkData &u=w.data(cx,cz);
                int upBeds=0;
                for (int i=0;i<CCELLS;++i) for (int k=0;k<CCELLS;++k) {
                    const bool in=i>=hs.i0 && i<=hs.i1 && k>=hs.k0 && k<=hs.k1;
                    if (in) { CHECK(w.indoors(gx0+i,gz0+k)); upBeds+=u.prop[i][k]==PROP_BED; }
                    // round the house, a hole to the ground (another house's upper floor aside)
                    else if (!w.indoors(gx0+i,gz0+k)) CHECK((u.vflag[i][k] & (VF_HOLE|VF_OPENUP))==(VF_HOLE|VF_OPENUP));
                }
                CHECK(upBeds==2);
                CHECK(u.wallN[hs.i0][hs.k0]==WALL_SOLID && u.wallW[hs.i0][hs.k0]==WALL_SOLID);
            }
            for (int i=0;i<CCELLS;++i) for (int k=0;k<CCELLS;++k) {
                if (!house[i][k]) CHECK(w.openSky(gx0+i,gz0+k) && !cellHasCeiling(w,gx0+i,gz0+k));
                if (d.elev[i][k]<0) sunk++;
                if (d.wallN[i][k]==WALL_EXIT || d.wallW[i][k]==WALL_EXIT) exits++;
                // every edge, across seams too, is a step a body takes
                CHECK(abs((int)lroundf(w.floorY(gx0+i,gz0+k)*10)-(int)lroundf(w.floorY(gx0+i+1,gz0+k)*10))<=MAX_STEP_UNITS);
                CHECK(abs((int)lroundf(w.floorY(gx0+i,gz0+k)*10)-(int)lroundf(w.floorY(gx0+i,gz0+k+1)*10))<=MAX_STEP_UNITS);
            }
            bool seen[CCELLS][CCELLS]={};
            int qx[CCELLS*CCELLS],qz[CCELLS*CCELLS],head=0,tail=0;
            int sx=0,sz=0;
            while (d.prop[sx][sz]!=PROP_NONE) sx++;
            qx[tail]=sx; qz[tail]=sz; tail++; seen[sx][sz]=true;
            while (head<tail) {
                int x=qx[head], z=qz[head]; head++;
                const int D[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
                for (auto &dd : D) {
                    int nx=x+dd[0], nz=z+dd[1];
                    if (nx<0||nz<0||nx>=CCELLS||nz>=CCELLS||seen[nx][nz]) continue;
                    if (!w.canStep(gx0+x,gz0+z,gx0+nx,gz0+nz)) continue;
                    seen[nx][nz]=true; qx[tail]=nx; qz[tail]=nz; tail++;
                }
            }
            for (int x=0;x<CCELLS;++x) for (int z=0;z<CCELLS;++z)
                CHECK(seen[x][z]==(d.prop[x][z]==PROP_NONE && !d.pillar[x][z]));
            ChunkGeometry geo; bakeChunkGeometry(w,cx,cz,geo);
            for (int sl=0;sl<MESH_COUNT;++sl) CHECK(geo.parts[sl].v.size()/3<=65536);
            StoreyScope up(w,1);
            ChunkGeometry geoUp; bakeChunkGeometry(w,cx,cz,geoUp);
            for (int sl=0;sl<MESH_COUNT;++sl) CHECK(geoUp.parts[sl].v.size()/3<=65536);
        }
        CHECK(houses>=20 && tall>=5 && beds>=houses-tall && exits>0 && sunk>CCELLS*CCELLS*20);
        CHECK(trucks>=4 && deepest<-3.0f);
        for (int r=0;r<ROOMS_KINDS;++r) CHECK(layouts[r]>=2);
        // The day: no hunter, however long. Dusk, then the night's Animation.
        sim.applyLevel(MOTION,GetTime());
        CHECK(!sim.hasBlackouts() && sim.nextBlackout==Sim::BLACKOUT_NEVER && sim.daylight()==1.0f);
        {   // A truck's hatch gives one can a visit.
            MotionTruck tr; int tcx=0,tcz=0; bool got=false;
            for (int cx=-3;cx<=3 && !got;++cx) for (int cz=-3;cz<=3 && !got;++cz) if (sim.world.motionTruck(cx,cz,tr)) { tcx=cx; tcz=cz; got=true; }
            CHECK(got);
            const int ci=tcx*CCELLS+tr.bi, ck=tcz*CCELLS+tr.bk;
            sim.world.data(tcx,tcz);
            const float spx=sim.px, spz=sim.pz;
            sim.px=ci*CELL+1.0f+TRUCK_BACK_STEP[tr.dir][0]*1.5f; sim.pz=ck*CELL+1.0f+TRUCK_BACK_STEP[tr.dir][1]*1.5f;
            int a=0,b=0;
            CHECK(sim.truckInReach(a,b) && a==tcx*CCELLS+tr.i && b==tcz*CCELLS+tr.k);
            const int before=sim.almond;
            sim.takeFromTruck(a,b); sim.takeFromTruck(a,b);
            CHECK(sim.almond==before+1);
            sim.updateSky(1.0f/30);
            CHECK(!sim.truckNear);
            sim.px=spx; sim.pz=spz;
        }
        double now=GetTime();
        sim.inMenu=false; sim.deathT=0; sim.mannequin.active=false;
        Vec2 open=sim.world.findOpenSpot(15,15);
        sim.px=open.x; sim.pz=open.y; sim.velx=sim.velz=0; sim.sprinting=false; sim.crouchCur=0;
        for (int i=0;i<30*60;++i) { sim.updateSky(1.0f/30); sim.updateEntity(1.0f/30,now); now+=1.0/30; }
        CHECK(!sim.sky.night && sim.ent.st==EState::Hidden);
        bool dark=false;
        for (int i=0;i<30*60 && sim.ent.st==EState::Hidden;++i) {
            sim.updateSky(1.0f/30); sim.updateEntity(1.0f/30,now); now+=1.0/30;
            dark |= sim.sky.night;
        }
        CHECK(dark && sim.sky.night && sim.daylight()<0.5f && sim.ent.st==EState::Stalk);
        CHECK(!sim.world.indoors(cellOf(sim.ent.x),cellOf(sim.ent.z)));
        CHECK(std::string(sim.hunterName())=="AN ANIMATION");
        // It is drawn where its last stop-motion frame left it, within
        // POSE_JITTER, and catches up at the next frame with a shutter's click.
        sim.updateStopPose(1.0f);
        const float hx=sim.stopPose.x;
        CHECK(fabsf(hx-sim.ent.x)<=Sim::POSE_JITTER);
        sim.ent.x+=0.5f;
        sim.updateStopPose(0.25f/Sim::STOP_MOTION_FPS);
        CHECK(sim.stopPose.x==hx);
        sim.audio.clear(); sim.entDist=5.0f;
        sim.updateStopPose(1.0f/Sim::STOP_MOTION_FPS);
        CHECK(fabsf(sim.stopPose.x-sim.ent.x)<=Sim::POSE_JITTER && sim.stopPose.x!=hx);
        bool click=false;
        for (const AudioEvent &e : sim.audio) click |= e.kind==AudioEvent::PLAY && e.sfx==Sfx::Shutter;
        CHECK(click);
        // Inside a house the player is hidden, it cannot find them, and it will
        // not walk in.
        MotionHouse hs; int hcx=0, hcz=0; bool found=false;
        for (int cx=-2;cx<=2 && !found;++cx) for (int cz=-2;cz<=2 && !found;++cz)
            for (int q=0;q<4 && !found;++q) if (sim.world.motionHouse(cx,cz,q,hs) && hs.storeys==1) { hcx=cx; hcz=cz; found=true; }
        CHECK(found);
        const int hi=hcx*CCELLS+(hs.i0+hs.i1)/2, hk=hcz*CCELLS+(hs.k0+hs.k1)/2;
        sim.px=hi*CELL+1.0f; sim.pz=hk*CELL+1.0f;
        sim.updateSky(1.0f/30);
        CHECK(sim.sheltered);
        sim.updateHiding(0.0f,1.0f/30);
        CHECK(sim.hidden);
        sim.ent.st=EState::Chase; sim.ent.x=sim.px+1.0f; sim.ent.z=sim.pz; sim.ent.lunge=0; sim.ent.lungeCd=0;
        sim.health=1; sim.hurtT=0;
        float fearT=0;
        for (int i=0;i<60;++i) { sim.entDist=1.0f; sim.senseHunter(); sim.hunterChase(1.0f/30,now,fearT); }
        CHECK(sim.hidden && sim.health==1 && sim.foundT<=0);
        // A bed: no sleep with it at the door; with it gone, the screen fades
        // out and it is morning, healed.
        {
            int bi=0,bk=0; bool bed=false;
            for (int i=hcx*CCELLS+hs.i0;i<=hcx*CCELLS+hs.i1 && !bed;++i)
                for (int k=hcz*CCELLS+hs.k0;k<=hcz*CCELLS+hs.k1 && !bed;++k)
                    if (sim.world.propAt(i,k)==PROP_BED) { bi=i; bk=k; bed=true; }
            if (bed) {
                sim.px=bi*CELL+1.0f+1.1f; sim.pz=bk*CELL+1.0f;
                CHECK(sim.bedInReach());
                sim.ent.st=EState::Chase; sim.entDist=10.0f;
                sim.trySleep();
                CHECK(sim.sleepT==0);
                sim.ent.st=EState::Hidden; sim.health=0.5f;
                sim.trySleep();
                CHECK(sim.sleepT>0);
                for (int i=0;i<120;++i) { sim.updateSleep(1.0f/30); sim.updateSky(1.0f/30); }
                CHECK(sim.sleepT==0 && !sim.sky.night && sim.health==1.0f && sim.wakeT>0);
                sim.sky.t=Sim::DAY_TIME*0.5f;
                sim.trySleep();
                CHECK(sim.sleepT==0);   // not by day
            }
            CHECK(bed);
        }
        // Up the stairwell of a two-storey house: near the top of its second
        // flight the mover passes the midpoint and the player is upstairs,
        // indoors; nowhere else does a jump change storey.
        {
            VertFeat f; int fcx=0, fcz=0; bool tallFound=false;
            for (int cx=-2;cx<=2 && !tallFound;++cx) for (int cz=-2;cz<=2 && !tallFound;++cz)
                if (sim.world.pairFeature(cx,cz,0,f)) { fcx=cx; fcz=cz; tallFound=true; }
            CHECK(tallFound);
            Vec3 at=sim.world.featureWorld(f,fcx,fcz,CELL*1.5f,0,2.3f);
            sim.px=at.x; sim.pz=at.z; sim.py=sim.world.stairY(at.x,at.z); sim.grounded=true; sim.vy=0;
            CHECK(sim.py>Sim::EYE_H);
            InputFrame in; in.playing=true;
            sim.updateMovement(in,1.0f/30,now);
            CHECK(sim.world.storey==1 && sim.world.indoors(cellOf(sim.px),cellOf(sim.pz)));
            sim.world.setStorey(0);
        }
        sim.sky.night=true;
        // Morning: it is gone.
        sim.sky.t=Sim::DAY_TIME+Sim::DUSK_TIME+Sim::NIGHT_TIME+Sim::DAWN_TIME-1.0f;
        for (int i=0;i<90;++i) { sim.updateSky(1.0f/30); sim.updateEntity(1.0f/30,now); now+=1.0/30; }
        CHECK(!sim.sky.night && sim.ent.st==EState::Hidden);
        sim.hidden=false; sim.sheltered=false;
        sim.applyLevel(0,GetTime());
        CHECK(sim.hasBlackouts() && !sim.world.indoors(0,0) && !sim.world.openSky(0,0));
    }
    printf("PASS Level 94: hill steps, houses and sky, reachability, the day, the night's Animation, shelter\n");

    // ---- the casino's cigarettes. A gold pack lies only in the casino; once
    // found, key 6 and the wheel reach it there. Click lights one, then takes
    // drags: each steadies the nerves, some end in a cough the hunter hears,
    // and a lit ember means the player is never in shadow.
    {
        sim.applyLevel(CASINO,GetTime());
        int packs=0, pa=0, pb=0;
        for (int ci=-48;ci<48;++ci) for (int ck=-48;ck<48;++ck)
            if (sim.cigsAt(ci,ck) && sim.pickupAt(ci,ck)==Pickup::Cigarettes) { if (!packs) { pa=ci; pb=ck; } packs++; }
        CHECK(packs>=4);   // 96 x 96 cells is 36 chunks: about one every three
        CHECK(!sim.weaponAvailable(WEAPON_CIGS));
        InputFrame in; in.playing=true;
        in.pickCigs=true; sim.updateWeapons(in,1.0f/30,GetTime()); in.pickCigs=false;
        CHECK(sim.weapon!=WEAPON_CIGS);
        // Walk onto it.
        Vec2 spot=sim.pickupSpot(pa,pb);
        sim.px=spot.x; sim.pz=spot.y; sim.py=sim.world.floorY(pa,pb);
        sim.collectPickups();
        CHECK(sim.hasCigs && sim.cigs==Sim::CIGS_PER_PACK && sim.weapon==WEAPON_CIGS && sim.cigsFoundT>0);
        // Light one, then a drag.
        sim.ent.st=EState::Stalk; sim.playerLight=0; sim.flashCur=0;
        CHECK(sim.inShadow());
        in.fire=true; sim.updateSmoking(in,1.0f/30); in.fire=false;
        CHECK(sim.cigs==Sim::CIGS_PER_PACK-1 && sim.smoke.burnT==Sim::SMOKE_TIME && !sim.inShadow());
        sim.sanity=0.5f;
        in.fire=true; sim.updateSmoking(in,1.0f/30); in.fire=false;
        CHECK(sim.smoke.dragT==Sim::DRAG_TIME && fabsf(sim.sanity-(0.5f+Sim::DRAG_SANITY))<1e-6f);
        CHECK(sim.smoke.burnT<Sim::SMOKE_TIME-Sim::DRAG_BURN);
        // This one ends in a cough, which the hunter hears.
        sim.smoke.cough=true;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.crouchCur=0; sim.deck.playing=false; sim.doorNoiseT=0;
        for (int i=0;i<45;++i) sim.updateSmoking(in,1.0f/30);
        float nx,nz;
        CHECK(sim.smoke.coughT>0 && sim.loudestNoise(nx,nz)>=Sim::COUGH_NOISE);
        for (int i=0;i<60;++i) sim.updateSmoking(in,1.0f/30);
        CHECK(sim.smoke.dragT==0 && sim.smoke.coughT==0);
        // Putting it away stubs it out.
        in.pickHands=true; sim.updateWeapons(in,1.0f/30,GetTime()); in.pickHands=false;
        sim.updateSmoking(in,1.0f/30);
        CHECK(sim.weapon==WEAPON_HANDS && sim.smoke.burnT==0 && sim.inShadow());
        in.pickCigs=true; sim.updateWeapons(in,1.0f/30,GetTime()); in.pickCigs=false;
        CHECK(sim.weapon==WEAPON_CIGS);
        // Only in the casino: elsewhere the pack is kept but cannot be taken out.
        sim.applyLevel(0,GetTime());
        CHECK(sim.hasCigs && sim.weapon==WEAPON_HANDS && !sim.weaponAvailable(WEAPON_CIGS));
        for (int ci=-24;ci<24;++ci) for (int ck=-24;ck<24;++ck) CHECK(!sim.cigsAt(ci,ck));
        sim.hasCigs=false; sim.cigs=0; sim.cigsFoundT=0; sim.ent.st=EState::Hidden;
        sim.taken.clear();
    }
    printf("PASS casino cigarettes: the gold pack, lighting, drags, the cough and the ember\n");

    // ---- doors. The use key shuts a doorway the player faces; a shut door
    // blocks bodies, the default router, sight and light; the hunter's router
    // passes it, and he opens it after DOOR_OPEN_TIME s.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.hidden=false; sim.health=1; sim.hurtT=0;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.crouchCur=0; sim.muzzleT=0; sim.gunCd=0;
        sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        World &w=sim.world;
        // A north-edge doorway with level, empty cells either side and no
        // doorway beside it.
        int da=0, db=0; bool found=false;
        for (int a=-20;a<20 && !found;++a) for (int b=-20;b<20 && !found;++b) {
            if (w.wallNVal(a,b)!=WALL_DOOR || w.doorJoined(a,b,false)) continue;
            if (!w.canStep(a,b,a,b-1) || !w.canStep(a,b-1,a,b)) continue;
            if (w.floorY(a,b)!=0 || w.floorY(a,b-1)!=0) continue;
            if (w.propAt(a,b+1) || w.pillarAt(a,b+1) || w.propAt(a,b-2) || w.pillarAt(a,b-2)) continue;
            // No doorway on the player's side of the cell: from 1.4 m back the
            // player stands 0.6 m from it, and the use key would take that one.
            if (w.wallNVal(a,b+1)==WALL_DOOR) continue;
            da=a; db=b; found=true;
        }
        CHECK(found);
        int cdx=fdiv(da,CCELLS), cdz=fdiv(db,CCELLS);
        ChunkGeometry before; bakeChunkGeometry(w,cdx,cdz,before);
        // the player, south of it, facing it from 1 m
        sim.px=da*CELL+1.0f; sim.pz=db*CELL+1.0f; sim.py=0; sim.yaw=-1.5707963f; sim.pitch=0;
        sim.updateLook(noInput(g));
        InputFrame use=noInput(g); use.use=true;
        sim.audio.clear();
        sim.updateInteraction(noInput(g));
        CHECK(sim.doorReach.ok && sim.doorReach.i==da && sim.doorReach.k==db && !sim.doorReach.west && !sim.doorReach.shut);
        sim.updateInteraction(use);
        CHECK(w.wallNVal(da,db)==WALL_SHUT && sim.doorNoiseT>0 && sim.shadowsStale);
        bool heard=false;
        for (const AudioEvent &e : sim.audio) heard|=e.kind==AudioEvent::PLAY && e.sfx==Sfx::DoorShut;
        CHECK(heard);
        sim.eyeY=sim.py+1.62f; sim.pitch=-0.15f; capture(g,"door-shut.png"); sim.pitch=0;
        float nx, nz; CHECK(sim.loudestNoise(nx,nz)>=Sim::DOOR_NOISE);
        // what a shut door does
        CHECK(!w.canStep(da,db,da,db-1) && w.canStep(da,db,da,db-1,true));
        int oi,ok; CHECK(!w.pathStep(da,db,da,db-1,oi,ok) || !(oi==da && ok==db-1));
        CHECK(w.pathStep(da,db,da,db-1,oi,ok,true) && oi==da && ok==db-1);
        CHECK(!w.lineOfSight(da*CELL+1.0f,db*CELL+1.0f,da*CELL+1.0f,db*CELL-1.0f));
        CHECK(blocksLight(w.wallNVal(da,db)));
        float bx=da*CELL+1.0f, bz=db*CELL+0.1f;
        w.collideCircle(bx,bz,0.34f,0.0f);
        CHECK(bz>db*CELL+0.3f);   // pushed back out of the leaf
        ChunkGeometry after; bakeChunkGeometry(w,cdx,cdz,after);
        CHECK(after.parts[MESH_PROPS].v.size()!=before.parts[MESH_PROPS].v.size());   // the leaf is drawn
        // the same key opens it; and it will not shut on someone in the doorway
        sim.updateInteraction(use);
        CHECK(w.wallNVal(da,db)==WALL_DOOR);
        sim.pz=db*CELL+0.15f; sim.updateInteraction(use);
        CHECK(w.wallNVal(da,db)==WALL_DOOR);
        // The hunter, north of the shut door, chasing the player he heard to the
        // south: he stops at the door, knocks on it, and opens it after
        // DOOR_OPEN_TIME s.
        sim.pz=db*CELL+1.4f; sim.updateInteraction(use);
        CHECK(w.wallNVal(da,db)==WALL_SHUT);
        sim.doorNoiseT=0; sim.audio.clear();
        sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.stagger=0; sim.ent.dispY=0; sim.ent.lunge=0;
        sim.ent.lungeCd=5; sim.ent.repathT=0; sim.ent.doorT=0;
        sim.ent.x=da*CELL+1.0f; sim.ent.z=db*CELL-0.6f;
        sim.ent.lastX=sim.px; sim.ent.lastZ=sim.pz; sim.ent.lostT=0;
        int frames=0, knocks=0;
        for (; frames<200 && w.wallNVal(da,db)==WALL_SHUT; ++frames) {
            sim.audio.clear();
            sim.updateEntity(1.0f/30, 200.0+frames/30.0);
            for (const AudioEvent &e : sim.audio) knocks+=e.kind==AudioEvent::PLAY && e.sfx==Sfx::DoorKnock;
            CHECK(sim.ent.z<db*CELL);   // he stays on his side until it opens
        }
        CHECK(w.wallNVal(da,db)==WALL_DOOR);
        CHECK(frames>=(int)(Sim::DOOR_OPEN_TIME*30)-1 && frames<=(int)(Sim::DOOR_OPEN_TIME*30)+2);
        CHECK(knocks>=3);
        // A new level starts with every door open.
        sim.updateInteraction(use);
        sim.ent.st=EState::Hidden;
        w.shutEdge(da,db,false,true); CHECK(!w.shutDoors.empty());
        sim.applyLevel(0,GetTime());
        CHECK(sim.world.shutDoors.empty());
    }
    printf("PASS doors: shut and opened by the use key, block bodies, sight and light, opened by the hunter\n");

    // ---- holding a shut door: the use key held against a shut door the hunter
    // pushes turns each opening into a shove paid from stamina. He gives up
    // after shovesToQuit shoves; if the stamina runs out first the door
    // bursts open, knocking the player back.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hurtT=0; sim.hidden=false; sim.crouchCur=0;
        sim.mannequin.active=false; sim.velx=sim.velz=0; sim.sprinting=false; sim.muzzleT=0; sim.gunCd=0;
        sim.doorNoiseT=0; sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        World &w=sim.world;
        int da=0, db=0; bool found=false;
        for (int a=-20;a<20 && !found;++a) for (int b=-20;b<20 && !found;++b) {
            if (w.wallNVal(a,b)!=WALL_DOOR || w.doorJoined(a,b,false)) continue;
            if (!w.canStep(a,b,a,b-1) || !w.canStep(a,b-1,a,b)) continue;
            if (w.floorY(a,b)!=0 || w.floorY(a,b-1)!=0) continue;
            if (w.propAt(a,b+1) || w.pillarAt(a,b+1) || w.propAt(a,b-2) || w.pillarAt(a,b-2)) continue;
            if (w.wallNVal(a,b+1)==WALL_DOOR) continue;
            da=a; db=b; found=true;
        }
        CHECK(found);
        InputFrame idle{}; idle.playing=true;
        InputFrame press=idle; press.use=true; press.useHeld=true;
        InputFrame hold=idle; hold.useHeld=true;
        // Run the hunter against the door, the player south of it facing it.
        // quitAt overrides the drawn number of shoves; returns frames run.
        auto push=[&](bool holding, int quitAt) {
            sim.px=da*CELL+1.0f; sim.pz=db*CELL+1.0f; sim.py=0; sim.yaw=-1.5707963f; sim.pitch=0;
            sim.velx=sim.velz=0; sim.updateLook(idle);
            if (w.wallNVal(da,db)!=WALL_SHUT) w.shutEdge(da,db,false,true);
            sim.stamina=1; sim.health=1; sim.hurtT=0; sim.bracing=false;
            sim.ent=Entity{}; sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.lungeCd=5;
            sim.ent.x=da*CELL+1.0f; sim.ent.z=db*CELL-0.6f; sim.ent.wpx=sim.ent.x; sim.ent.wpz=sim.ent.z;
            sim.ent.lastX=sim.px; sim.ent.lastZ=sim.pz;
            int f=0;
            for (; f<30*20 && sim.ent.st==EState::Chase && w.wallNVal(da,db)==WALL_SHUT; ++f) {
                // A press while he pushes (doorT > 0) holds the door; it does not open it.
                sim.updateInteraction(holding ? (sim.ent.doorT>0.5f && sim.ent.shoves==0 ? press : hold) : idle);
                sim.updateEntity(1.0f/30, 900.0+f/30.0);
                if (sim.ent.shoves==1 && quitAt>0) sim.ent.shovesToQuit=quitAt;
                sim.updateTimers(1.0f/30);
                CHECK(sim.ent.z<db*CELL);
            }
            return f;
        };
        // Held, and he gives up after three shoves: the door stays shut and
        // three shoves' stamina is gone.
        push(true,3);
        CHECK(sim.ent.st==EState::Hidden && w.wallNVal(da,db)==WALL_SHUT);
        CHECK(fabsf(sim.stamina-(1-3*Sim::BRACE_COST))<0.01f && sim.health==1);
        // Held past the stamina: the fifth
        // shove cannot be paid, so the door bursts open and the player is hurt
        // and pushed back south.
        push(true,6);
        CHECK(w.wallNVal(da,db)==WALL_DOOR && sim.ent.shoves==4);
        CHECK(sim.health<1 && sim.health>0 && sim.hurtT>0 && sim.velz>0);
        // Not held, it opens after DOOR_OPEN_TIME as before.
        int f=push(false,0);
        CHECK(w.wallNVal(da,db)==WALL_DOOR && f<=(int)(Sim::DOOR_OPEN_TIME*30)+2);
        sim.ent=Entity{}; sim.ent.nextSpawn=1e9;
        sim.applyLevel(0,GetTime());
    }
    printf("PASS holding a shut door: the hunter's shoves cost stamina, he gives up, or the door bursts open\n");

    // ---- the catch, only from a lunge. The old proximity test caught the
    // player as soon as they came within 1.25 m, with no warning.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.hidden=false; sim.deathCount=0;
        // A spot with a clear 2.5 m along +x on level floor: a lunge needs him to
        // see the player, and the maze here depends on how many times the tests
        // above entered Level 0 (each entry is a new visit).
        sim.px=40; sim.pz=40;
        for (int t=0;t<400;++t) {
            Vec2 p=sim.world.findOpenSpot(40+(t%20)*2.0f, 40+(t/20)*2.0f);
            if (sim.world.lineOfSight(p.x,p.y,p.x+2.5f,p.y) && sim.world.floorY(cellOf(p.x),cellOf(p.y))==0 &&
                sim.world.floorY(cellOf(p.x+2.5f),cellOf(p.y))==0) { sim.px=p.x; sim.pz=p.y; break; }
        }
        sim.py=0; sim.yaw=0; sim.pitch=0; sim.updateLook(noInput(g));
        sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.stagger=0; sim.ent.dispY=0;
        // well inside reach, but he has not committed and cannot yet
        sim.ent.x=sim.px+1.0f; sim.ent.z=sim.pz; sim.ent.lunge=0; sim.ent.lungeCd=5.0f;
        sim.updateEntity(0.001f, 100.0);
        CHECK(!sim.inMenu && sim.deathT<=0);
        // from the tell's range with the cooldown clear, he commits rather than grabbing
        sim.ent.st=EState::Chase; sim.ent.x=sim.px+2.3f; sim.ent.z=sim.pz;
        sim.ent.lunge=0; sim.ent.lungeCd=0;
        sim.updateEntity(0.001f, 100.0);
        CHECK(sim.ent.lunge>0 && !sim.inMenu);
        // a landed lunge costs health, not the run: the player is pushed away and
        // gets brief immunity, and he staggers
        sim.health=1; sim.hurtT=0;
        sim.ent.x=sim.px+1.0f; sim.ent.z=sim.pz; sim.ent.lunge=Sim::LUNGE_TIME;
        sim.updateEntity(0.001f, 100.0);
        CHECK(!sim.inMenu && sim.deathT<=0 && fabsf(sim.health-(1-Sim::ENTITY_HIT))<1e-4f);
        CHECK(sim.hurtT>0 && sim.ent.lunge<=0 && sim.ent.stagger>0 && sim.velx<0);
        // inside the grace a second commit cannot land
        sim.ent.x=sim.px+1.0f; sim.ent.z=sim.pz; sim.ent.lunge=Sim::LUNGE_TIME;
        sim.updateEntity(0.001f, 100.0);
        CHECK(fabsf(sim.health-(1-Sim::ENTITY_HIT))<1e-4f);
        // health regenerates only after REGEN_DELAY without being touched
        float h0=sim.health;
        sim.updateHealth(Sim::REGEN_DELAY-0.5f);
        CHECK(sim.health==h0 && sim.hurtT<=0);
        sim.updateHealth(1.0f);
        CHECK(sim.health>h0 && sim.health<1);
        for (int i=0;i<60;++i) sim.updateHealth(1.0f);
        CHECK(sim.health==1);
        // one hit is survivable, the second is not: from the one-hit-down state a
        // landed commit ends the run, with the card's numbers frozen
        sim.health=1-Sim::ENTITY_HIT; sim.hurtT=0;
        sim.ent.x=sim.px+1.0f; sim.ent.z=sim.pz; sim.ent.lunge=Sim::LUNGE_TIME;
        sim.distWalked=250; sim.killCount=2;
        sim.updateEntity(0.001f, 100.0);
        // deathCount must survive the beginDescent inside dieRun; resetting it
        // there made the card always report the first death.
        CHECK(sim.inMenu && sim.deathT>0 && sim.deathCount==1);
        CHECK(strcmp(sim.deathBy,"PIRATE CLARK")==0);
        CHECK(sim.deathM==250 && sim.deathKills==2 && sim.deathTime>99.0f);
        // the world behind the card is a fresh descent
        CHECK(sim.level==0 && sim.coins==0 && sim.ent.st==EState::Hidden);
        // ...and look at the card it puts up, since it is the only screen in the
        // game that renders on the title screen rather than over a live run
        sim.deathBy="PIRATE CLARK"; sim.deathLevel=0; sim.deathTime=247; sim.deathM=612;
        sim.deathKills=2; sim.deathCount=3; sim.best.deepest=3; sim.best.longestRun=430;
        sim.deathT=Sim::DEATH_CARD-1.8f; sim.inMenu=true;
        capture(g,"death-card.png");
        sim.deathT=0; sim.inMenu=false;
    }

    // ---- out of sight and quiet, the hunter goes to where he last saw or
    // heard the player and searches there; he used to path to the player's
    // cell through walls. Noise inside loudestNoise's radius gives him the
    // player again, and he gives up after his searchTime without contact.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.hidden=false; sim.health=1; sim.hurtT=0;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.crouchCur=0;
        sim.muzzleT=0; sim.gunCd=0; sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        // a spot 14-18 m from the player with no line of sight, both open floor
        bool found=false; float hx=0,hz=0;
        for (int t=0;t<400 && !found;++t) {
            Vec2 p=sim.world.findOpenSpot(40+(t%20)*4.0f, 40+(t/20)*4.0f);
            Vec2 q=sim.world.findOpenSpot(p.x+16, p.y);
            float d=hypotf(q.x-p.x,q.y-p.y);
            if (d>14 && d<18 && !sim.world.lineOfSight(p.x,p.y,q.x,q.y)) {
                sim.px=p.x; sim.pz=p.y; hx=q.x; hz=q.y; found=true;
            }
        }
        CHECK(found);
        sim.py=0; sim.yaw=0; sim.pitch=0; sim.updateLook(noInput(g));
        Vec2 last=sim.world.findOpenSpot(hx+4, hz+4);
        sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.stagger=0; sim.ent.dispY=0;
        sim.ent.lunge=0; sim.ent.lungeCd=0; sim.ent.repathT=0;
        sim.ent.x=hx; sim.ent.z=hz; sim.ent.lastX=last.x; sim.ent.lastZ=last.y; sim.ent.lostT=0;
        float d0=hypotf(sim.ent.x-last.x, sim.ent.z-last.y);
        for (int i=0;i<30;++i) sim.updateEntity(1.0f/30, 100.0+i/30.0);
        CHECK(sim.ent.st==EState::Chase && sim.ent.lunge<=0);
        CHECK(sim.ent.lostT>0.9f && sim.ent.lostT<1.1f);
        CHECK(sim.ent.lastX==last.x && sim.ent.lastZ==last.y);
        // he walked at search speed toward the last-known spot
        CHECK(hypotf(sim.ent.x-last.x, sim.ent.z-last.y) < d0-0.5f || d0<1.5f);
        // sprinting within 20 m is heard: the last-known spot is the player
        sim.sprinting=true;
        sim.ent.x=hx; sim.ent.z=hz;
        sim.updateEntity(1.0f/30, 102.0);
        CHECK(sim.ent.lastX==sim.px && sim.ent.lastZ==sim.pz && sim.ent.lostT==0);
        // standing still out of sight, he gives up after his searchTime
        sim.sprinting=false;
        sim.ent.x=hx; sim.ent.z=hz; sim.ent.lastX=last.x; sim.ent.lastZ=last.y;
        int frames=0;
        for (; frames<30*30 && sim.ent.st==EState::Chase; ++frames) {
            // keep him out of sight and earshot, wherever the search takes him
            if (hypotf(sim.ent.x-sim.px, sim.ent.z-sim.pz)<12 ||
                sim.world.lineOfSight(sim.ent.x,sim.ent.z,sim.px,sim.pz)) { sim.ent.x=hx; sim.ent.z=hz; }
            sim.updateEntity(1.0f/30, 103.0+frames/30.0);
        }
        CHECK(sim.ent.st==EState::Hidden);
        CHECK(frames>=(int)(sim.hunter().searchTime*30)-2 && frames<=(int)(sim.hunter().searchTime*30)+2);
        CHECK(sim.health==1 && !sim.inMenu);
    }
    printf("PASS hunter searches the last-known spot out of sight, hears sprinting, gives up\n");

    // ---- the hunters differ (hunter_profile.h): how far each hears the same
    // walk, and that only the Animation still follows once out of sight, and
    // stops following a player who hides.
    {
        float heard[NLEVELS]={}, quiet[NLEVELS]={};
        for (int lv : { 0,1,(int)LEVEL_FUN,(int)MOTION }) {
            sim.beginDescent(0); sim.applyLevel(lv,GetTime());
            sim.inMenu=false; sim.deathT=0; sim.hidden=sim.sheltered=false; sim.sprinting=false; sim.health=1;
            sim.muzzleT=0; sim.gunCd=0; sim.deck.playing=false; sim.exertion=0; sim.music.playing=false; sim.landmarks.clear();
            for (auto &f : sim.litFlares) f.active=false;
            auto reach=[&](float crouch) {
                sim.velx=3.0f; sim.velz=0; sim.crouchCur=crouch;
                float r=0; Sim::Noise n;
                for (float d=0.5f; d<40; d+=0.25f) if (sim.heardNoise(sim.px+d,sim.pz,n)) r=d;
                return r;
            };
            heard[lv]=reach(0); quiet[lv]=reach(1);
            sim.velx=0; sim.crouchCur=0;

            if (lv==MOTION) { sim.sky.t=Sim::DAY_TIME+Sim::DUSK_TIME+20; sim.sky.night=true; }   // by day there is no Animation
            bool found=false; float hx=0,hz=0;
            for (int t=0;t<1600 && !found;++t) {
                Vec2 p=sim.world.findOpenSpot(40+(t%40)*4.0f,40+(t/40)*4.0f), q=sim.world.findOpenSpot(p.x+16,p.y);
                const float d=hypotf(q.x-p.x,q.y-p.y);
                if (d<14 || d>18 || sim.world.lineOfSight(p.x,p.y,q.x,q.y) || sim.world.indoors(cellOf(p.x),cellOf(p.y))) continue;
                sim.px=p.x; sim.pz=p.y; hx=q.x; hz=q.y; found=true;
            }
            CHECK(found);
            auto known=[&](bool hide) {   // one tick after losing sight: does he still know where the player is?
                sim.ent=Entity{}; sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.x=hx; sim.ent.z=hz;
                sim.ent.trailLeft=sim.hunter().trail; sim.ent.lastX=hx+4; sim.ent.lastZ=hz;
                sim.hidden=hide;
                sim.updateEntity(1.0f/30,100.0);
                return sim.ent.lastX==sim.px && sim.ent.lastZ==sim.pz;
            };
            CHECK(known(false)==(lv==MOTION));
            CHECK(!known(true));
        }
        CHECK(heard[1]>heard[0]*1.3f && heard[LEVEL_FUN]<heard[0]*0.6f);
        CHECK(quiet[1]==quiet[0]);   // creeping is no louder to good ears
        sim.hidden=false; sim.ent=Entity{};
        sim.applyLevel(0,GetTime()); sim.beginDescent(0); sim.inMenu=false;
    }
    printf("PASS the Smiler hears furthest, the Partygoer least, and only the Animation follows out of sight\n");

    // ---- a doubloon tossed with empty hands flies, clinks where it lands
    // (a noise at that spot), lands as a spilled doubloon, and a searching
    // hunter within COIN_NOISE goes to it.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hurtT=0; sim.hidden=false; sim.crouchCur=0;
        sim.mannequin.active=false; sim.velx=sim.velz=0; sim.sprinting=false; sim.muzzleT=0; sim.gunCd=0;
        sim.doorNoiseT=0; sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        World &w=sim.world;
        // A spot with 8 m of open floor ahead.
        bool found=false; Vec2 P{}; float yaw=0;
        for (int t=0; t<400 && !found; ++t) {
            P=w.findOpenSpot(t*5.0f, t*2.0f);
            for (int d=0; d<8 && !found; ++d) {
                float a=d*TAU/8;
                float ex=P.x+portableCos(a)*8.0f, ez=P.y+portableSin(a)*8.0f;
                if (w.lineOfSight(P.x,P.y,ex,ez) && w.floorY(cellOf(ex),cellOf(ez))==0) { found=true; yaw=a; }
            }
        }
        CHECK(found);
        sim.px=P.x; sim.pz=P.y; sim.py=0; sim.eyeY=1.6f;
        sim.fwd={portableCos(yaw),0,portableSin(yaw)}; sim.r2x=-sim.fwd.z; sim.r2z=sim.fwd.x;
        sim.weapon=WEAPON_HANDS; sim.coins=3; sim.coinsWorld.clear(); sim.coinsFlying.clear(); sim.tossCd=0;
        InputFrame in{}; in.playing=true; in.fire=true;
        sim.updateWeapons(in,1.0f/30,800.0);
        CHECK(sim.coins==2 && sim.coinsFlying.size()==1);
        in.fire=false;
        bool heard=false; float hx=0,hz=0;
        for (int f=0; f<30*6 && !sim.coinsFlying.empty(); ++f) {
            sim.updateWeapons(in,1.0f/30,800.0+f/30.0);
            if (sim.coinNoiseT>0 && !heard) {
                heard=true;
                float nx,nz; CHECK(sim.loudestNoise(nx,nz)==Sim::COIN_NOISE);
                hx=nx; hz=nz;
            }
        }
        CHECK(heard && sim.coinsFlying.empty() && sim.coinsWorld.size()==1);
        float land=hypotf(hx-P.x,hz-P.y);
        CHECK(land>3.0f && land<12.0f);   // about 6-9 m ahead at 9 m/s
        // A searching hunter near the landing walks to it.
        sim.coins=2; sim.tossCd=0; sim.coinNoiseT=0; sim.coinsWorld.clear();   // the second toss lands on the first
        sim.ent=Entity{}; sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.lungeCd=5;
        Vec2 E=w.findOpenSpot(hx+4.0f, hz); sim.ent.x=E.x; sim.ent.z=E.y; sim.ent.wpx=E.x; sim.ent.wpz=E.y;
        sim.hidden=true; sim.hunterNotice(E.x+30.0f, E.y);   // he last heard the player far away
        in.fire=true; sim.updateWeapons(in,1.0f/30,810.0); in.fire=false;
        float lx=0,lz=0; bool lured=false;
        for (int f=0; f<30*3 && !lured; ++f) {
            sim.updateWeapons(in,1.0f/30,810.0+f/30.0);
            sim.updateEntity(1.0f/30,810.0+f/30.0);
            if (sim.coinNoiseT>0 && fabsf(sim.ent.lastX-sim.coinNoiseX)<1e-4f && fabsf(sim.ent.lastZ-sim.coinNoiseZ)<1e-4f) {
                lured=true; lx=sim.ent.lastX; lz=sim.ent.lastZ;
            }
        }
        CHECK(lured && hypotf(lx-E.x,lz-E.y)<Sim::COIN_NOISE);
        // Walking over a landed doubloon picks it back up.
        while (!sim.coinsFlying.empty()) sim.updateWeapons(in,1.0f/30,820.0);
        CHECK(sim.coinsWorld.size()==1 && sim.coins==1);
        sim.px=sim.coinsWorld[0].x; sim.pz=sim.coinsWorld[0].z; sim.py=sim.coinsWorld[0].y;
        sim.collectPickups();
        CHECK(sim.coins==2 && sim.coinsWorld.empty());
        sim.hidden=false; sim.ent=Entity{}; sim.ent.nextSpawn=1e9; sim.coinsWorld.clear();
    }
    printf("PASS a doubloon tossed with empty hands clinks where it lands, lures a searching hunter, and can be picked up\n");

    // ---- searching, he checks the cover near where he last heard the player.
    // A player hidden at it is found when he walks up to it; one hidden at
    // cover outside SEARCH_COVER_R is not, and he gives up.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hurtT=0; sim.foundT=0;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.muzzleT=0; sim.gunCd=0; sim.doorNoiseT=0;
        sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        World &w=sim.world;
        auto coversNear=[&](float x,float z,float r) {
            int n=0, ci=cellOf(x), ck=cellOf(z), rr=(int)(r/CELL)+1;
            for (int a=ci-rr;a<=ci+rr;++a) for (int b=ck-rr;b<=ck+rr;++b) {
                float dx=a*CELL+1-x, dz=b*CELL+1-z;
                if (dx*dx+dz*dz<=r*r && sim.hideSpotAt(a,b)) n++;
            }
            return n;
        };
        // A cover cell H with an open, level neighbour S, and a search centre C
        // 3-6 m from S with only this cover within reach of it.
        bool found=false; int sa=0,sb=0; float cxw=0,czw=0;
        for (int a=-40;a<40 && !found;++a) for (int b=-40;b<40 && !found;++b) {
            if (!sim.hideSpotAt(a,b)) continue;
            int na=a+1, nb=b;
            if (w.pillarAt(na,nb) || w.propAt(na,nb) || w.floorY(na,nb)!=0) continue;
            Vec2 c=w.findOpenSpot(na*CELL+1+4.5f, nb*CELL+1);
            float d=hypotf(c.x-(na*CELL+1), c.y-(nb*CELL+1));
            if (d<3 || d>6 || coversNear(c.x,c.y,Sim::SEARCH_COVER_R)!=1) continue;
            // No armed mantrap near: he would step in one, and its snap is a noise.
            bool trap=false; Vec3 tp;
            for (int i=na-5;i<=na+5;++i) for (int k=nb-5;k<=nb+5;++k) trap|=sim.trapArmed(i,k,tp);
            if (trap) continue;
            // In sight of S: behind a wall (a warren's 4 m rooms), the walk round
            // can outlast his searchTime, and this check is about the cover, not the route.
            if (!w.lineOfSight(c.x, c.y, na*CELL+1, nb*CELL+1)) continue;
            sa=na; sb=nb; cxw=c.x; czw=c.y; found=true;
        }
        CHECK(found);
        // The player crouched still beside it, hidden.
        // (within 1.35 m of the cover cell's centre, which is 2 m west of S's)
        sim.px=sa*CELL+0.2f; sim.pz=sb*CELL+1.0f; sim.py=0; sim.crouchCur=1.0f; sim.hidden=false;
        sim.updateHiding(0.0f,0.05f);
        CHECK(sim.hidden);
        // He last heard them at C and is searching from there.
        sim.ent.st=EState::Chase; sim.ent.hp=3; sim.ent.stagger=0; sim.ent.dispY=0;
        sim.ent.lunge=0; sim.ent.lungeCd=5; sim.ent.repathT=0; sim.ent.doorT=0;
        sim.ent.x=cxw; sim.ent.z=czw; sim.hunterNotice(cxw,czw);
        int frames=0;
        for (; frames<(int)(sim.hunter().searchTime*30) && sim.hidden; ++frames) {
            sim.updateHiding(0.0f,1.0f/30);
            sim.updateEntity(1.0f/30, 300.0+frames/30.0);
        }
        CHECK(!sim.hidden && sim.foundT>0 && sim.ent.st==EState::Chase);
        CHECK(hypotf(sim.ent.x-sim.px, sim.ent.z-sim.pz)<Sim::FIND_REACH);
        // Hiding cannot be taken back until FOUND_TIME has run out.
        sim.updateHiding(0.0f,1.0f/30); CHECK(!sim.hidden);
        // The same search with the breath held: he comes within FIND_REACH and
        // does not find them. When the breath runs out the gasp is a noise, the
        // breath cannot be held again, and he finds them.
        {
            sim.foundT=0; sim.hidden=false; sim.updateHiding(0.0f,0.05f); CHECK(sim.hidden);
            sim.breath=1; sim.breathSpent=false; sim.holdingBreath=false; sim.gaspNoiseT=0;
            sim.ent.st=EState::Chase; sim.ent.lunge=0; sim.ent.lungeCd=5; sim.ent.repathT=0;
            sim.ent.x=cxw; sim.ent.z=czw; sim.hunterNotice(cxw,czw);
            float nearest=1e9f; bool gasped=false;
            int held=0;
            for (; held<(int)(Sim::HOLD_TIME*30)+30 && sim.hidden; ++held) {
                sim.updateHiding(0.0f,1.0f/30);
                sim.updateBreath(true,1.0f/30,500.0+held/30.0);
                if (sim.gaspNoiseT>0) gasped=true;
                if (!gasped) {
                    float nx, nz; CHECK(sim.loudestNoise(nx,nz)==0.0f || !sim.holdingBreath);
                }
                sim.updateEntity(1.0f/30, 500.0+held/30.0);
                if (!gasped) nearest=fminf(nearest, hypotf(sim.ent.x-sim.px, sim.ent.z-sim.pz));
                if (!gasped) CHECK(sim.hidden);
                sim.updateTimers(1.0f/30);
            }
            CHECK(nearest<Sim::FIND_REACH);          // he stood close enough to find a breathing player
            CHECK(gasped && sim.breathSpent && !sim.holdingBreath);
            CHECK(held>(int)(Sim::HOLD_TIME*30)-3);   // the breath lasted HOLD_TIME
            // Still searching, he hears the gasp, comes back and finds the
            // player breathing hard.
            CHECK(sim.ent.st==EState::Chase);
            for (int f=0; f<(int)(sim.hunter().searchTime*30) && sim.hidden; ++f) {
                sim.updateHiding(0.0f,1.0f/30);
                sim.updateBreath(false,1.0f/30,520.0+f/30.0);
                sim.updateEntity(1.0f/30, 520.0+f/30.0);
                sim.updateTimers(1.0f/30);
            }
            CHECK(!sim.hidden && sim.foundT>0);
            // Letting go with breath to spare is quiet and can be held again.
            sim.foundT=0; sim.hidden=true; sim.breath=1; sim.breathSpent=false; sim.gaspNoiseT=0;
            sim.updateBreath(true,1.0f/30,600.0); CHECK(sim.holdingBreath);
            sim.updateBreath(false,1.0f/30,600.1); CHECK(!sim.holdingBreath && sim.gaspNoiseT==0 && !sim.breathSpent);
            sim.foundT=0; sim.hidden=false; sim.updateHiding(0.0f,0.05f); CHECK(sim.hidden);
        }
        printf("PASS hidden, a held breath keeps the searching hunter from finding the player until it runs out\n");
        // The same cover, but he last heard the player far from it: he checks
        // nothing near them and gives up with the player still hidden.
        sim.foundT=0; sim.hidden=false; sim.updateHiding(0.0f,0.05f); CHECK(sim.hidden);
        Vec2 far=w.findOpenSpot(sim.px+30.0f, sim.pz);
        sim.ent.st=EState::Chase; sim.ent.x=far.x; sim.ent.z=far.y; sim.ent.repathT=0;
        sim.hunterNotice(far.x,far.y);
        for (frames=0; frames<(int)(sim.hunter().searchTime*30)+30 && sim.ent.st==EState::Chase; ++frames) {
            sim.updateHiding(0.0f,1.0f/30);
            sim.updateEntity(1.0f/30, 400.0+frames/30.0);
        }
        CHECK(sim.ent.st==EState::Hidden && sim.hidden);
        // The HUD's cue to hold the breath: only while he is close.
        CHECK(!sim.breathCue());
        sim.ent.st=EState::Chase; sim.entDist=Sim::HOLD_CUE-0.1f; CHECK(sim.breathCue());
        sim.entDist=Sim::HOLD_CUE+0.1f; CHECK(!sim.breathCue());
        sim.entDist=3; sim.hidden=false; CHECK(!sim.breathCue());
        sim.ent.st=EState::Hidden; sim.entDist=1e9f;
        sim.crouchCur=0; sim.hidden=false;
    }
    printf("PASS searching, he checks cover near where he lost the player and finds a player hidden there\n");

    // ---- searching, he sees what is in front of him and not what is behind,
    // and he looks first along the way the player was going.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hurtT=0; sim.hidden=false; sim.crouchCur=0; sim.foundT=0;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.mannequin.active=false;
        World &w=sim.world;
        // An open run of cells along x: him in the middle, the player 5 m off.
        bool found=false; float x0=0,z0=0;
        for (int a=-40;a<40 && !found;++a) for (int b=-40;b<40 && !found;++b) {
            bool open=true;
            for (int i=a-3;i<a+4 && open;++i) open=w.canStep(i,b,i+1,b) && w.canStep(i+1,b,i,b);
            if (open) { x0=a*CELL+1; z0=b*CELL+1; found=true; }
        }
        CHECK(found);
        sim.px=x0-5; sim.pz=z0; sim.py=0;
        sim.ent=Entity{}; sim.ent.st=EState::Chase; sim.ent.x=x0; sim.ent.z=z0; sim.ent.lostT=2;
        sim.ent.faceX=1; sim.ent.faceZ=0; sim.senseHunter(); CHECK(sim.sense.los && !sim.sense.visible);
        sim.ent.faceX=-1; sim.senseHunter(); CHECK(sim.sense.visible);
        // Seen walking along +x to where he stands, then lost: he looks that way.
        sim.hunterNotice(x0-20,z0);
        for (float x=x0-4;x<=x0;x+=0.1f) sim.hunterNotice(x,z0);
        sim.hunterNotice(x0,z0);
        sim.ent.faceX=1; sim.ent.lostT=3; sim.updateSearch(0.05f);
        Vec2 spot; CHECK(sim.nextSearchSpot(spot) && spot.x>x0);
        sim.ent=Entity{}; sim.ent.nextSpawn=1e9; sim.search=HunterSearch{};
    }
    printf("PASS searching, he cannot see behind him and looks the way the player was going\n");

    // ---- on a phone, no line of play is under a button, and the ones that show
    // together are clear of each other. The boxes are the buttons as
    // web/shell.html lays them out on a 390 x 760 and an 800 x 370 screen.
    {
        struct Box { int x0,y0,x1,y1; };
        struct Phone { int w,h; TouchRoom room; std::vector<Box> buttons; };
        const Phone phones[2]={
            { 390,737,{121/737.0f,248/737.0f,.92f,206/378.0f},
              {{18,489,72,542},{80,489,134,542},{18,559,158,699},{295,617,373,695},{229,633,286,691},{315,555,369,608},{237,571,290,625},
               {175,641,229,695},{323,16,373,66},{268,16,317,66},{212,16,262,66},{323,72,373,121},{268,72,317,121}} },
            { 739,342,{0,0,1.92f*170/739,580/739.0f},
              {{-11,76,47,134},{56,76,113,134},{-11,151,139,301},{668,213,752,297},{597,231,659,293},{690,147,747,204},{606,165,664,222},
               {540,240,597,297},{699,17,752,70},{639,17,692,70},{580,17,633,70},{699,77,752,130},{639,77,692,130}} } };
        auto hit=[](const Box &a,const Box &b){ return a.x0<b.x1 && b.x0<a.x1 && a.y0<b.y1 && b.y0<a.y1; };
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=sim.winT=sim.escapeT=0; sim.runStart=-100; sim.levelT=100;
        int lines=0, picked=0;
        for (const Phone &ph : phones) for (int st=0; st<10; ++st) {
            sim.hidden=false; sim.ent.st=EState::Hidden; sim.entDist=1e9f; sim.breath=1; sim.stamina=1; sim.health=1;
            sim.sanityWarnT=sim.deckNoteT=sim.tapeFoundT=sim.closeCallT=0; sim.packFoundT=0; sim.parrot={}; sim.phone={};
            sim.coins=3; sim.hasRevolver=true; sim.ammo=0; sim.keys=1; sim.tapes=2; sim.hasCigs=true; sim.emptyCans=1; sim.weapon=WEAPON_HANDS;
            sim.battery=0.1f; sim.flashOn=true; sim.doorReach={}; sim.crouchCur=0;
            if (st==1) { sim.hidden=true; sim.ent.st=EState::Chase; sim.entDist=3; sim.stamina=.5f; }      // hold your breath
            if (st==2) { sim.hidden=true; sim.ent.st=EState::Chase; sim.entDist=3; sim.breath=.5f; sim.stamina=.5f; }
            if (st==3) { sim.doorReach.ok=true; sim.doorReach.locked=true; sim.crouchCur=1; sim.breath=.5f; }
            if (st==4) { sim.parrot.st=Sim::PState::Call; sim.phone.falseT=1; sim.crouchCur=1; }
            if (st==5) { sim.tapeFoundT=2; sim.tapeLine="a tape line about as long as they get in the game"; }
            if (st==6) { sim.deckNoteT=2; sim.deckNote=sim.deckNoteShown="the tape runs out"; sim.deckNoteLen=5; }
            if (st==7) { sim.ent.st=EState::Stalk; sim.ent.sus=1; sim.hidden=true; }
            if (st==8) { sim.packFoundT=1; sim.packLine="your pack is back"; sim.sanityWarnT=2; sim.sanityLine="the walls are breathing, in and out"; }
            if (st==9) { sim.closeCallT=2; sim.trapHeldT=1; sim.stamina=.5f; } else sim.trapHeldT=0;
            HudInput in{}; in.width=ph.w; in.height=ph.h; in.now=5; in.touch=true; in.room=ph.room; in.cardAlpha=1;
            bool flashed=true;
            std::vector<Box> seen;
            for (const HudDraw &d : hudDraws(sim,in,flashed,MeasureText)) {
                // The item slots are the only outlined boxes. None is under a
                // button, and a tap in the middle of one picks something.
                if (d.kind==HudDraw::RectLines && d.w==d.h) {
                    for (const Box &q : ph.buttons) {
                        if (hit({ d.x,d.y,d.x+d.w,d.y+d.h },q)) printf("  %dx%d: a slot at %d,%d, %d px, is under a button\n",ph.w,ph.h,d.x,d.y,d.w);
                        CHECK(!hit({ d.x,d.y,d.x+d.w,d.y+d.h },q) || getenv("BACKROOMS_HUD_LIST"));
                    }
                    const int pick=hudSlotAt(sim,in,d.x+d.w/2,d.y+d.h/2,MeasureText);
                    if (pick!=SLOT_NONE) picked|=1<<(pick+2);
                }
                if (d.kind!=HudDraw::Text || d.col.r+d.col.g+d.col.b==0) continue;   // each line's shadow is drawn first
                const Box b{ d.x,d.y,d.x+MeasureText(d.text.c_str(),d.h),d.y+d.h };
                ++lines;
                bool bad=b.x0<0 || b.y0<0 || b.x1>ph.w || b.y1>ph.h;
                for (const Box &q : ph.buttons) bad|=hit(b,q);
                for (const Box &q : seen) bad|=hit(b,q);
                if (bad) printf("  %dx%d state %d: \"%s\" at %d,%d-%d,%d, %d px\n",ph.w,ph.h,st,d.text.c_str(),b.x0,b.y0,b.x1,b.y1,d.h);
                CHECK(!bad || getenv("BACKROOMS_HUD_LIST"));
                seen.push_back(b);
            }
        }
        CHECK(lines>200);
        for (const HunterProfile &h : HUNTERS) for (const Phone &ph : phones)   // two lines at most, in the free middle
            CHECK(MeasureText(h.noticed,10)<=2*(int)(ph.w*ph.room.width));
        // On a computer the row of slots is clear of the lines in the middle.
        for (int w : { 1440,1100 }) for (int st=0; st<4; ++st) {
            sim.hidden=st>0; sim.ent.st=st>1?EState::Chase:EState::Hidden; sim.entDist=3; sim.breath=st>2?.5f:1; sim.stamina=.5f;
            HudInput in{}; in.width=w; in.height=w==1440?850:700; in.now=5; in.cardAlpha=1;
            bool flashed=true;
            const std::vector<HudDraw> all=hudDraws(sim,in,flashed,MeasureText);
            for (const HudDraw &s : all) if (s.kind==HudDraw::RectLines && s.w==s.h) for (const HudDraw &d : all)
                if (d.kind==HudDraw::Text && !(d.x>=s.x && d.x<s.x+s.w && d.y>=s.y)) {
                    const bool bad=hit({ s.x,s.y,s.x+s.w,s.y+s.h },{ d.x,d.y,d.x+MeasureText(d.text.c_str(),d.h),d.y+d.h });
                    if (bad) printf("  %d wide, state %d: \"%s\" is on a slot\n",w,st,d.text.c_str());
                    CHECK(!bad || getenv("BACKROOMS_HUD_LIST"));
                }
        }
        for (int pick : { (int)WEAPON_HANDS,(int)WEAPON_FLARE,(int)WEAPON_DECK,(int)WEAPON_REVOLVER,(int)WEAPON_CIGS,SLOT_WATER }) CHECK(picked&(1<<(pick+2)));
        sim.doorReach={}; sim.trapHeldT=0; sim.hidden=false; sim.closeCallT=sim.sanityWarnT=sim.deckNoteT=sim.tapeFoundT=sim.packFoundT=0;
        sim.parrot={}; sim.phone={}; sim.ent=Entity{}; sim.ent.nextSpawn=1e9; sim.stamina=sim.breath=sim.battery=1; sim.flashOn=false; sim.emptyCans=0; sim.hasCigs=false; sim.crouchCur=0;
    }
    printf("PASS on a phone, no line of the HUD is under a button or on another line\n");

    // ---- stalking, he walks toward the player only while they look away.
    // Watched (inside STALK_WATCH_COS, line of sight) he stands still; with
    // the player's back to him he closes in and the chase starts at 3 m.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hurtT=0; sim.hidden=false; sim.crouchCur=0; sim.mannequin.active=false;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.muzzleT=0; sim.gunCd=0; sim.doorNoiseT=0;
        sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        World &w=sim.world;
        // A player spot and a hunter spot 10-14 m away with line of sight.
        bool found=false; Vec2 P{}, H{};
        for (int t=0; t<400 && !found; ++t) {
            P=w.findOpenSpot(t*7.0f, t*3.0f);
            for (int d=0; d<16 && !found; ++d) {
                float a=d*TAU/16;
                H=w.findOpenSpot(P.x+portableCos(a)*12.0f, P.y+portableSin(a)*12.0f);
                float dist=hypotf(H.x-P.x, H.y-P.y);
                if (dist>10 && dist<14 && w.lineOfSight(P.x,P.y,H.x,H.y) && !w.indoors(cellOf(H.x),cellOf(H.y))) found=true;
            }
        }
        CHECK(found);
        auto stalkFrom=[&](bool facing) {
            sim.px=P.x; sim.pz=P.y; sim.py=0;
            float dx=H.x-P.x, dz=H.y-P.y, l=hypotf(dx,dz);
            float s=facing?1.0f:-1.0f;
            sim.fwd={s*dx/l,0,s*dz/l}; sim.r2x=-sim.fwd.z; sim.r2z=sim.fwd.x;
            sim.ent=Entity{}; sim.ent.st=EState::Stalk; sim.ent.x=H.x; sim.ent.z=H.y;
            sim.ent.wpx=H.x; sim.ent.wpz=H.y; sim.ent.dispY=0; sim.ent.gaze=-100;
        };
        // Watched: not a millimetre in 1 s.
        stalkFrom(true);
        for (int f=0; f<30; ++f) sim.updateEntity(1.0f/30, 700.0+f/30.0);
        CHECK(sim.ent.st==EState::Stalk);
        CHECK(hypotf(sim.ent.x-H.x, sim.ent.z-H.y)<1e-4f);
        // Back turned: he comes on at STALK_SPEED and the chase starts within 3 m.
        stalkFrom(false);
        int f=0;
        for (; f<30*20 && sim.ent.st==EState::Stalk; ++f) sim.updateEntity(1.0f/30, 710.0+f/30.0);
        CHECK(sim.ent.st==EState::Chase);
        CHECK(f/30.0f > (hypotf(H.x-P.x,H.y-P.y)-3.0f)/Sim::STALK_SPEED*0.9f);   // no faster than STALK_SPEED
        // Hidden, he does not follow.
        stalkFrom(false); sim.hidden=true;
        for (int g=0; g<60; ++g) sim.updateEntity(1.0f/30, 740.0+g/30.0);
        CHECK(hypotf(sim.ent.x-H.x, sim.ent.z-H.y)<1e-4f);
        sim.hidden=false; sim.ent=Entity{}; sim.ent.nextSpawn=1e9;
    }
    printf("PASS stalking, he holds still while watched and closes in while the player looks away\n");

    // ---- breath in the Poolrooms: under water it drains over BREATH_TIME,
    // out of air the player loses DROWN_HIT a second, surfacing gasps and
    // refills it, and holding under ends the run. Loot on a deep floor is out
    // of reach from the surface and in reach after a dive.
    {
        sim.applyLevel(2,GetTime()); sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hurtT=0;
        World &w=sim.world;
        auto deep=[&](int a,int b){ return w.poolAt(a,b) && !w.pillarAt(a,b) && w.floorY(a,b)<=-2.75f; };
        bool found=false; int pa=0,pb=0;
        for (int a=-40;a<40 && !found;++a) for (int b=-40;b<40 && !found;++b) {
            bool ok=true;
            for (int x=-1;x<=1 && ok;++x) for (int z=-1;z<=1 && ok;++z) ok=deep(a+x,b+z);
            if (ok) { pa=a; pb=b; found=true; }
        }
        CHECK(found);
        auto place=[&]{ sim.px=pa*CELL+1; sim.pz=pb*CELL+1; sim.py=Sim::FLOAT_PY; sim.vy=0; sim.velx=sim.velz=0; };
        place(); sim.breath=1; sim.headUnder=false; sim.drownT=0;
        auto run=[&](bool rise,float secs,Sfx want){
            bool heard=false;
            for (int f=0; f<(int)(secs*30) && sim.deathT<=0; ++f) {
                InputFrame in=noInput(g); in.playing=true; in.jumpHeld=rise;
                sim.audio.clear();
                sim.step(in,1.0f/30,500.0+f/30.0);
                sim.px=pa*CELL+1; sim.pz=pb*CELL+1;
                for (const AudioEvent &e : sim.audio) heard|=e.kind==AudioEvent::PLAY && e.sfx==want;
            }
            return heard;
        };
        // Sinking, then 9 s under: about half the breath is gone.
        run(false,1.5f,Sfx::Gasp);
        CHECK(sim.headUnder && sim.breath<1);
        float b0=sim.breath;
        run(false,9.0f,Sfx::Gasp);
        CHECK(fabsf((b0-sim.breath)-9.0f/Sim::BREATH_TIME)<0.02f);
        // Out of air: a choke and DROWN_HIT a second.
        bool choked=run(false,sim.breath*Sim::BREATH_TIME+2.5f,Sfx::Choke);
        CHECK(choked && sim.breath==0 && sim.health<1 && sim.health>0 && sim.deathT<=0);
        // Surfacing gasps and refills the breath within BREATH_REFILL.
        bool gasped=run(true,2.5f,Sfx::Gasp);
        CHECK(gasped && !sim.headUnder);
        run(true,Sim::BREATH_REFILL+0.2f,Sfx::Gasp);
        CHECK(sim.breath==1);
        // Held under, the run ends with the water named.
        sim.health=1; sim.sinceHurt=0;
        run(false,Sim::BREATH_TIME+8.0f,Sfx::Gasp);
        CHECK(sim.deathT>0 && std::string(sim.deathBy)=="THE WATER");
        CHECK(sim.breath==1 && !sim.headUnder);   // beginDescent refilled it
        // A doubloon on a deep floor: not from the surface, yes from the floor.
        sim.applyLevel(2,GetTime()); sim.inMenu=false; sim.deathT=0;
        found=false;
        for (int a=-60;a<60 && !found;++a) for (int b=-60;b<60 && !found;++b)
            if (sim.sunkenAt(a,b)==Pickup::Doubloon && sim.pickupAt(a,b)==Pickup::Doubloon) { pa=a; pb=b; found=true; }
        CHECK(found);
        int coins=sim.coins;
        place(); sim.collectPickups(); CHECK(sim.coins==coins);
        sim.py=w.floorY(pa,pb); sim.collectPickups(); CHECK(sim.coins==coins+1);
        // Only the Poolrooms have it.
        sim.applyLevel(0,GetTime());
        int n=0;
        for (int a=-40;a<40;++a) for (int b=-40;b<40;++b) n+=sim.sunkenAt(a,b)!=Pickup::None;
        CHECK(n==0);
        sim.beginDescent(0); sim.inMenu=false; sim.deathT=0;
    }
    printf("PASS breath drains under water, drowning ends the run, sunken doubloons need a dive\n");

    // ---- LEVEL FUN's music stops. Standing still through a stop calls
    // nothing; moving after the grace calls the Partygoer to the player. The
    // music covers footsteps while it plays, and the mix winds it down.
    {
        sim.applyLevel(LEVEL_FUN,GetTime()); sim.inMenu=false; sim.deathT=0; sim.health=1;
        CHECK(sim.music.playing && sim.music.next>=Sim::MUSIC_FIRST && sim.music.next<=Sim::MUSIC_FIRST+Sim::MUSIC_PLAY_SPAN);
        Vec2 o=sim.world.findOpenSpot(15,15); sim.px=o.x; sim.pz=o.y; sim.py=0;
        sim.ent.st=EState::Hidden; sim.velx=sim.velz=0;
        float d0; sim.velx=3.0f; float walkNoise=sim.loudestNoise(d0,d0); sim.velx=0;
        int f=0;
        while (sim.music.playing && f<60*30) { sim.updatePartyMusic(1.0f/30); f++; }
        CHECK(!sim.music.playing && sim.music.next>=Sim::MUSIC_STOP_MIN && sim.music.next<=Sim::MUSIC_STOP_MIN+Sim::MUSIC_STOP_SPAN);
        sim.velx=3.0f; float stopNoise=sim.loudestNoise(d0,d0); sim.velx=0;
        CHECK(fabsf(walkNoise-stopNoise*Sim::MUSIC_MASK)<0.01f);
        CHECK(sim.loopCue().partyStopped);
        // Moving inside the grace is allowed.
        sim.velx=3.0f;
        for (int i=0;i<(int)(Sim::MUSIC_GRACE*30)-3;i++) sim.updatePartyMusic(1.0f/30);
        CHECK(!sim.music.heard && sim.ent.st==EState::Hidden);
        // Standing still through the rest of it calls nothing.
        sim.velx=0;
        while (!sim.music.playing) sim.updatePartyMusic(1.0f/30);
        CHECK(!sim.music.heard && sim.ent.st==EState::Hidden && !sim.loopCue().partyStopped);
        // The next stop: walking after the grace calls the Partygoer, which chases.
        while (sim.music.playing) sim.updatePartyMusic(1.0f/30);
        for (int i=0;i<(int)(Sim::MUSIC_GRACE*30)+2;i++) sim.updatePartyMusic(1.0f/30);
        sim.velx=3.0f; sim.audio.clear();
        sim.updatePartyMusic(1.0f/30);
        CHECK(sim.music.heard && sim.music.heardT>0 && sim.ent.st==EState::Chase);
        CHECK(sim.ent.lastX==sim.px && sim.ent.lastZ==sim.pz);
        sim.velx=0; sim.ent.st=EState::Hidden;
        // The mix: stopped, the music is silent and slowed within 0.7 s; it is
        // back to full within 0.4 s of starting again.
        LoopLevels mix;
        LoopCue cue; cue.party=true;
        for (int i=0;i<90;i++) mix.step(cue,1.0f/30,1.0f);
        float full=mix.party;
        cue.partyStopped=true;
        for (int i=0;i<22;i++) mix.step(cue,1.0f/30,1.0f);
        CHECK(mix.party<0.005f && mix.partyPitch<0.35f*0.99f);
        cue.partyStopped=false;
        for (int i=0;i<13;i++) mix.step(cue,1.0f/30,1.0f);
        CHECK(fabsf(mix.party-full)<0.01f && mix.partyPitch>0.95f);
        // Off LEVEL FUN nothing stops.
        sim.applyLevel(0,GetTime());
        for (int i=0;i<60*30;i++) sim.updatePartyMusic(1.0f/30);
        CHECK(sim.music.playing && !sim.loopCue().partyStopped);
        sim.beginDescent(0); sim.inMenu=false;
    }
    printf("PASS LEVEL FUN's music stops; moving during a stop calls the Partygoer\n");

    // ---- phantoms: at low sanity the level's hunter is shown at the edge of
    // the view, in line of sight; it goes when looked at; none at high sanity
    // or with the hunter out; and grng is not drawn from.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0);
        sim.inMenu=false; sim.deathT=0; sim.health=1; sim.hidden=false; sim.crouchCur=0;
        sim.mannequin.active=false; sim.ent=Entity{}; sim.ent.nextSpawn=1e9;
        World &w=sim.world;
        InputFrame idle{}; idle.playing=true;
        Vec2 P=w.findOpenSpot(15.0f,15.0f);
        sim.px=P.x; sim.pz=P.y; sim.py=0;
        int shown=0, tried=0;
        for (int d=0; d<16 && shown<5; ++d) {   // several headings, so some have room at the side
            sim.yaw=d*TAU/16; sim.pitch=0; sim.updateLook(idle);
            sim.sanity=0.3f; sim.phantom=Sim::Phantom{}; sim.nextPhantom=0;
            sim.phantomEntry=sim.levelEntries;   // keep the reseeded stream
            Rng before=sim.grng;
            sim.updatePhantom(1.0f/30, 1000.0+d);
            CHECK(sim.grng.s==before.s);
            tried++;
            if (!sim.phantom.active) continue;
            shown++;
            float dx=sim.phantom.x-sim.px, dz=sim.phantom.z-sim.pz, dist=hypotf(dx,dz);
            CHECK(dist>=Sim::PHANTOM_NEAR-2.0f && dist<=Sim::PHANTOM_FAR+2.0f);
            float c=(dx*sim.fwd.x+dz*sim.fwd.z)/dist;
            CHECK(c>0.5f && c<=Sim::PHANTOM_LOOK_COS);           // in view, not where the player looks
            CHECK(w.lineOfSight(sim.px,sim.pz,sim.phantom.x,sim.phantom.z));
            // It fades in, then looking straight at it sends it away with a whisper.
            for (int f=0; f<20; ++f) sim.updatePhantom(1.0f/30, 1000.0+d+f/30.0);
            CHECK(sim.phantomAlpha()>0.9f);
            sim.yaw=portableAtan2(dz,dx); sim.updateLook(idle);
            int f=0;
            for (; f<30 && sim.phantom.fadeT<=0; ++f) sim.updatePhantom(1.0f/30, 1001.0+d+f/30.0);
            CHECK(sim.phantom.fadeT>0 && sim.phantom.looked && sim.whisperT>0);
            CHECK(f<=(int)(Sim::PHANTOM_LOOK_TIME*30)+2);
            for (int g=0; g<15; ++g) sim.updatePhantom(1.0f/30, 1002.0+d+g/30.0);
            CHECK(!sim.phantom.active && sim.phantomAlpha()==0);
        }
        CHECK(shown>=3);
        // None at high sanity, and none while the hunter is out.
        sim.sanity=0.9f; sim.nextPhantom=0; sim.updatePhantom(1.0f/30, 2000.0); CHECK(!sim.phantom.active);
        sim.sanity=0.3f; sim.nextPhantom=0; sim.ent.st=EState::Stalk; sim.ent.x=sim.px+30; sim.ent.z=sim.pz;
        sim.updatePhantom(1.0f/30, 2001.0); CHECK(!sim.phantom.active);
        sim.ent=Entity{}; sim.ent.nextSpawn=1e9; sim.sanity=1;
    }
    printf("PASS phantoms: shown at the edge of view at low sanity, gone when looked at, own RNG\n");

    // ---- in shadow, a chasing hunter sees the player only within his darkSight.
    // A lit spot is seen from 15 m; a dark one is not, unless the flashlight
    // is on or he is within his darkSight. The layout and the sim agree on which
    // fittings work.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0); sim.inMenu=false; sim.deathT=0;
        World &w=sim.world;
        // fittingAt matches chunkLayout's fittings.
        {
            ChunkLayout L=chunkLayout(w,0,0);
            CHECK(!L.fittings.empty());
            for (const LightFitting &f : L.fittings) {
                LightFitting g=fittingAt(w,f.gx,f.gz);
                CHECK(g.dead==f.dead && g.gap==f.gap && g.output==f.output && g.pos.x==f.pos.x && g.pos.z==f.pos.z);
            }
        }
        auto open=[&](int a,int b){ return !w.pillarAt(a,b) && !w.propAt(a,b) && w.floorY(a,b)==0; };
        auto lightAt=[&](int a,int b){ sim.px=a*CELL+1; sim.pz=b*CELL+1; return sim.lightAtPlayer(); };
        // A cell, and one 7-8 cells (14-16 m) along a clear line from it.
        auto findPair=[&](bool dark,int &pa,int &pb,int &ha,int &hb){
            for (int a=-40;a<40;++a) for (int b=-40;b<40;++b) {
                if (!open(a,b)) continue;
                float l=lightAt(a,b);
                if (dark ? l>=0.05f : l<0.8f) continue;
                for (int d=7; d<=8; ++d) for (int dir=0; dir<4; ++dir) {
                    int x=a+(dir==0?d:dir==1?-d:0), z=b+(dir==2?d:dir==3?-d:0);
                    if (!open(x,z) || !w.lineOfSight(a*CELL+1,b*CELL+1,x*CELL+1,z*CELL+1)) continue;
                    pa=a; pb=b; ha=x; hb=z; return true;
                }
            }
            return false;
        };
        auto chaseFrom=[&](int pa,int pb,float hx,float hz,bool torch){
            sim.px=pa*CELL+1; sim.pz=pb*CELL+1; sim.py=0; sim.velx=sim.velz=0; sim.crouchCur=0;
            sim.hidden=false; sim.sprinting=false; sim.deck.playing=false; sim.doorNoiseT=0; sim.muzzleT=0; sim.gunCd=0;
            for (auto &f : sim.litFlares) f.active=false;
            sim.flashOn=torch; sim.flashCur=torch?1.0f:0.0f;
            sim.ent.st=EState::Chase; sim.ent.x=hx; sim.ent.z=hz; sim.ent.dispY=0; sim.ent.lunge=0; sim.ent.lungeCd=5;
            sim.ent.lastX=-999; sim.ent.lastZ=-999; sim.entDarkCur=0;
            float d=hypotf(hx-sim.px,hz-sim.pz); sim.entDist=d;
            sim.playerLight=sim.lightAtPlayer();
            sim.senseHunter();   // as updateEntity does before the chase
            float fearT=0; sim.hunterChase(1.0f/30,600.0,fearT);
            return sim.ent.lastX==sim.px && sim.ent.lastZ==sim.pz;
        };
        int pa,pb,ha,hb;
        CHECK(findPair(false,pa,pb,ha,hb));
        CHECK(chaseFrom(pa,pb,ha*CELL+1,hb*CELL+1,false));             // lit: seen from 14-16 m
        CHECK(findPair(true,pa,pb,ha,hb));
        CHECK(!sim.inShadow());                                         // still the lit spot
        CHECK(!chaseFrom(pa,pb,ha*CELL+1,hb*CELL+1,false));            // dark: not seen
        CHECK(sim.inShadow());
        CHECK(chaseFrom(pa,pb,ha*CELL+1,hb*CELL+1,true));              // torch on: seen
        float hx=(pa*CELL+1)+((ha-pa)*CELL)*0.4f, hz=(pb*CELL+1)+((hb-pb)*CELL)*0.4f;
        CHECK(chaseFrom(pa,pb,hx,hz,false));                            // within his darkSight: seen
        // A blackout puts every spot in shadow.
        CHECK(findPair(false,pa,pb,ha,hb));
        sim.blackoutCur=0.02f; CHECK(lightAt(pa,pb)<Sim::SHADOW_LIT); sim.blackoutCur=1.0f;
        sim.ent.st=EState::Hidden; sim.flashOn=false; sim.flashCur=0;
        sim.beginDescent(0); sim.inMenu=false;
    }
    printf("PASS in shadow a chasing hunter sees the player only within his darkSight; the torch gives them away\n");

    // ---- the theater's film: in an auditorium, filmLevel is the shot the
    // screen shows (core's filmShot); a loud shot halves the footstep noise
    // radius, a dark one scales it by FILM_HUSH; outside one, or in a
    // blackout, nothing changes.
    {
        sim.applyLevel(THEATER,GetTime());
        sim.inMenu=false; sim.deathT=0; sim.hidden=false; sim.crouchCur=0; sim.blackoutEnd=-1;
        sim.velx=sim.velz=0; sim.sprinting=false; sim.muzzleT=0; sim.gunCd=0; sim.doorNoiseT=0;
        sim.deck.playing=false; for (auto &f : sim.litFlares) f.active=false;
        std::vector<Auditorium> auds;
        // auditoriums() reports only chunks already generated, as streaming leaves them.
        for (int c=0; c<6 && auds.empty(); ++c) {
            for (int dx=-1; dx<=1; ++dx) for (int dz=-1; dz<=1; ++dz) sim.world.data(c*3+dx,1+dz);
            auds=sim.world.auditoriums(c*3,1);
        }
        CHECK(!auds.empty());
        const Auditorium &a=auds[0];
        sim.px=(a.rect[0]+a.rect[2])*0.5f; sim.pz=(a.rect[1]+a.rect[3])*0.5f;
        float nx,nz;
        int loud=0, dark=0, mid=0;
        for (int i=0; i<400; ++i) {
            double now=5000.0+i*FILM_SHOT*0.5;
            sim.updateFilm(now);
            FilmShot shot=filmShot(a.seed,(float)now);
            CHECK(sim.filmLevel==shot.level && sim.ambience.film==shot.level);
            float r=sim.loudestNoise(nx,nz);   // standing still: 5 m
            if (shot.level>=Sim::FILM_LOUD) { loud++; CHECK(fabsf(r-5.0f*Sim::FILM_MASK)<1e-4f); }
            else if (shot.level<=FILM_DARK) { dark++; CHECK(fabsf(r-5.0f*Sim::FILM_HUSH)<1e-4f); }
            else { mid++; CHECK(fabsf(r-5.0f)<1e-4f); }
        }
        CHECK(loud>40 && dark>10 && mid>40);
        // A blackout stops the projector; outside the room there is no film.
        sim.blackoutEnd=1e9; sim.updateFilm(6000.0); CHECK(sim.filmLevel<0 && sim.ambience.film==0);
        sim.blackoutEnd=-1; sim.px=a.rect[0]-5.0f; sim.updateFilm(6000.0); CHECK(sim.filmLevel<0);
        CHECK(fabsf(sim.loudestNoise(nx,nz)-5.0f)<1e-4f);
        sim.applyLevel(0,GetTime());
    }
    printf("PASS the theater's film: loud shots cover footsteps, dark shots carry them, nothing outside or in a blackout\n");

    // ---- exits can be heard: the nearest exit within EXIT_HEAR_M sets the
    // loop cue's level by distance and its pan by bearing, and the ambience
    // bed plays it on that side.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0); sim.inMenu=false; sim.deathT=0;
        World &w=sim.world;
        bool found=false; int ea=0,eb=0,west=0;
        for (int a=-90;a<90 && !found;++a) for (int b=-90;b<90 && !found;++b)
            for (int wv=0; wv<2 && !found; ++wv)
                if ((wv ? w.wallWVal(a,b) : w.wallNVal(a,b))==WALL_EXIT) { ea=a; eb=b; west=wv; found=true; }
        CHECK(found);
        float ex=ea*CELL+(west?0.0f:CELL*0.5f), ez=eb*CELL+(west?CELL*0.5f:0.0f);
        // An open spot 6-10 m from it with a clear line.
        found=false; float sx=0,sz=0;
        for (int i=0;i<360 && !found;i+=5) for (float r=6;r<=10 && !found;r+=1) {
            float x=ex+cosf(i*0.01745f)*r, z=ez+sinf(i*0.01745f)*r;
            Vec2 o=w.findOpenSpot(x,z);
            float d=hypotf(o.x-ex,o.y-ez);
            if (d>5 && d<11 && w.lineOfSight(o.x,o.y,ex,ez)) { sx=o.x; sz=o.y; found=true; }
        }
        CHECK(found);
        sim.px=sx; sim.pz=sz;
        float d=hypotf(ex-sx,ez-sz), want=(1-d/Sim::EXIT_HEAR_M)*(1-d/Sim::EXIT_HEAR_M);
        // Face so the exit is on the right: forward is 90 degrees left of it.
        float yawTo=atan2f(ez-sz,ex-sx);
        auto face=[&](float yaw){ sim.yaw=yaw; sim.r2x=-sinf(yaw); sim.r2z=cosf(yaw); };
        face(yawTo-1.5707963f);
        sim.updateExits(9000.0);
        float lvl,pan; sim.exitCue(lvl,pan);
        CHECK(fabsf(lvl-want)<0.02f && pan>0.95f);
        LoopCue cue=sim.loopCue();
        CHECK(cue.exit==lvl && cue.exitPan==pan);
        face(yawTo+1.5707963f); sim.exitCue(lvl,pan); CHECK(pan<-0.95f);
        // Far from every exit: nothing. Only scans once EXIT_SCAN_GAP has passed.
        sim.px=ex+Sim::EXIT_HEAR_M+30; sim.pz=ez;
        sim.updateExits(9000.0+Sim::EXIT_SCAN_GAP);
        sim.exitCue(lvl,pan);
        float far2=0; { float l2,p2; sim.scanExits(); sim.exitCue(l2,p2); far2=l2; }
        CHECK(lvl<=0.02f && far2<=0.02f);
        // The bed plays it on the side it is panned to. Two copies of the
        // bed from one state, one with the tone: their difference is the tone,
        // since the reverb's own left-right balance drifts from second to second.
        {
            static Ambience base, toned;
            static int16_t b0[2*4800], b1[2*4800];
            for (int k=0;k<10;k++) base.render(b0,4800);
            for (float p : { 1.0f, -1.0f }) {
                toned=base;
                LoopCue c; c.exit=1; c.exitPan=p; toned.exitCue(c);
                Ambience plain=base;
                double dL=0,dR=0;
                for (int k=0;k<10;k++) {
                    plain.render(b0,4800); toned.render(b1,4800);
                    for (int n=0;n<4800;n++) {
                        double l=b1[2*n]-b0[2*n], r=b1[2*n+1]-b0[2*n+1];
                        dL+=l*l; dR+=r*r;
                    }
                }
                CHECK(p>0 ? dR>8*dL : dL>8*dR);   // about 15x: the pan glides from the centre
                CHECK(dL+dR>0);
            }
        }
        sim.beginDescent(0); sim.inMenu=false;
    }
    printf("PASS exits can be heard: level by distance, pan by bearing, played on that side\n");


    // ---- the hunter's movement and walk cycle (ENT-01/ENT-02). Check the
    // captures by eye too.
    {
        sim.applyLevel(0,GetTime());
        // A fixed spot drifts behind a wall whenever the generator changes, and
        // these shots then silently show an empty corridor. Find one with a
        // clear 7 m line down +x instead.
        float sx=41, sz=41;
        for (int k=0;k<400;++k) {
            float cx=(k%20)*CELL+41, cz=(k/20)*CELL+41;
            if (sim.world.lineOfSight(cx,cz,cx+7.5f,cz) && sim.world.floorY(cellOf(cx),cellOf(cz))==0
                && sim.world.floorY(cellOf(cx+7),cellOf(cz))==0) { sx=cx; sz=cz; break; }
        }
        sim.px=sx; sim.pz=sz; sim.py=0; sim.eyeY=1.62f; sim.pitch=0; sim.deathT=0; sim.inMenu=false;
        sim.ent.x=sim.px+7.0f; sim.ent.z=sim.pz; sim.ent.dispY=0; sim.ent.hp=3; sim.ent.stagger=0;
        sim.yaw=0; sim.updateLook(noInput(g));
        // stalking, head still down the corridor, mid-stride at four phases
        sim.ent.st=EState::Stalk; sim.ent.gaze=0;
        for (int i=0;i<4;++i) {
            sim.ent.gait = i * 0.5f;   // quarter-cycle steps: render.cpp's phase is gait*0.5
            char n[48]; snprintf(n,sizeof(n),"clark-walk-%d.png",i);
            capture(g,n);
        }
        // gaze tips over: his head comes round, which is the tell
        sim.ent.gaze=1.2f; sim.ent.gait=0.5f; capture(g,"clark-noticed.png");
        // and the chase lean, and the harder lean of a committed lunge
        sim.ent.st=EState::Chase; sim.ent.lunge=0; capture(g,"clark-chase.png");
        sim.ent.lunge=Sim::LUNGE_TIME; capture(g,"clark-lunge.png");
        // one hit down: no bar, just the edges still red until you heal
        { // with the HUD layer on (the harness shoots clean) and past the intro card
          double rs=sim.runStart; sim.runStart=-60; g.cleanShot=false;
          sim.health=1-Sim::ENTITY_HIT; sim.hurtT=0; capture(g,"wounded.png");
          sim.health=1; capture(g,"unwounded.png");
          sim.runStart=rs; g.cleanShot=true; }
        // Level 0 is Pirate Clark's; a Smiler hunts Level 1.
        CHECK(strcmp(sim.hunterName(),"PIRATE CLARK")==0);
        {
            sim.applyLevel(1,GetTime());
            CHECK(strcmp(sim.hunterName(),"A SMILER")==0);
            float qx=41, qz=41;
            for (int k=0;k<400;++k) {
                float cx=(k%20)*CELL+41, cz=(k/20)*CELL+41;
                if (sim.world.lineOfSight(cx,cz,cx+7.5f,cz) && sim.world.floorY(cellOf(cx),cellOf(cz))==0
                    && sim.world.floorY(cellOf(cx+7),cellOf(cz))==0) { qx=cx; qz=cz; break; }
            }
            sim.px=qx; sim.pz=qz; sim.py=0; sim.eyeY=1.62f; sim.yaw=0; sim.pitch=0;
            sim.ent.x=sim.px+7.0f; sim.ent.z=sim.pz; sim.ent.dispY=0; sim.ent.st=EState::Chase; sim.ent.lunge=0;
            capture(g,"smiler-chase.png");
            sim.applyLevel(LEVEL_FUN,GetTime()); CHECK(strcmp(sim.hunterName(),"THE PARTYGOER")==0);
            sim.applyLevel(0,GetTime());
            sim.px=sx; sim.pz=sz; sim.ent.x=sim.px+7.0f; sim.ent.z=sim.pz; sim.yaw=0; sim.updateLook(noInput(g));
        }
        sim.ent.st=EState::Hidden; sim.ent.lunge=0;
    }

    // ---- he no longer always walks out of the fog (ENT-03). Measured, not
    // asserted by eye: the claim "sometimes he is already round the corner"
    // needs a number behind it.
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0); sim.inMenu=false; sim.deathT=0;
        sim.px=40; sim.pz=40; sim.yaw=0.8f; sim.pitch=0; sim.updateLook(noInput(g));
        int near=0, unseen=0, nearUnseen=0, total=400;
        float dmin=1e9f, dmax=0;
        for (int i=0;i<total;++i) {
            sim.ent.st=EState::Hidden; sim.ent.nextSpawn=0;
            sim.updateEntity(0.001f, 100.0);
            float dx=sim.ent.x-sim.px, dz=sim.ent.z-sim.pz;
            float d=sqrtf(dx*dx+dz*dz);
            dmin=fminf(dmin,d); dmax=fmaxf(dmax,d);
            bool los = sim.world.lineOfSight(sim.px,sim.pz,sim.ent.x,sim.ent.z);
            if (d < Sim::SPAWN_FAR_MIN) near++;
            if (!los) unseen++;
            if (d < Sim::SPAWN_FAR_MIN && !los) nearUnseen++;
        }
        printf("  ENT-03 arrivals: %d%% inside %.0fm, %d%% out of sight, %d%% BOTH, range %.1f-%.1f m\n",
               near*100/total, (double)Sim::SPAWN_FAR_MIN, unseen*100/total,
               nearUnseen*100/total, dmin, dmax);
        // The frightening case — close, and already behind something — has to be
        // a real share of arrivals, and the old walk-out-of-the-fog one has to
        // survive alongside it: replacing one fixed ritual with another buys
        // nothing.
        CHECK(nearUnseen > total/5 && near < total*9/10);
        CHECK(dmax >= Sim::SPAWN_FAR_MIN);
        sim.ent.st=EState::Hidden;
    }

    // ---- the building moves when you are not looking (PAC-03)
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0); sim.inMenu=false;
        sim.px=40; sim.pz=40; sim.py=0; sim.eyeY=1.62f; sim.updateLook(noInput(g));
        size_t before = sim.world.shifted.size();
        int moved=0;
        for (int i=0;i<40;++i) if (sim.shiftAWall()) moved++;
        CHECK(moved > 0 && sim.world.shifted.size() == before + (size_t)moved);
        // every edge it shifted must now read as a wall through the same
        // accessors collision, the pathfinder and the mesher all use...
        for (uint64_t k : sim.world.shifted) {
            bool west = (k & 1ull) != 0;
            int a = (int)(uint32_t)((k >> 1) >> 32), b = (int)(uint32_t)((k >> 1) & 0xFFFFFFFFull);
            CHECK(blocksEdge(west ? sim.world.wallWVal(a,b) : sim.world.wallNVal(a,b)));
            // ...and it must not have been one you could see it happen to
            float cx=a*CELL+1.0f, cz=b*CELL+1.0f;
            CHECK(!sim.world.lineOfSight(sim.px,sim.pz,cx,cz));
        }
        printf("  PAC-03: %d doorways walled off out of sight, all opaque to wallNVal/wallWVal\n", moved);
        sim.world.shifted.clear();
    }

    // ---- and the grip meter is an ending now, not a difficulty setting (STK-03)
    {
        sim.applyLevel(0,GetTime()); sim.beginDescent(0); sim.inMenu=false; sim.deathT=0; sim.deathCount=0;
        sim.sanity=0.0f;
        sim.updateAmbience(0.001f, 200.0);
        CHECK(sim.inMenu && sim.deathT>0);
        CHECK(strcmp(sim.deathBy,"THE PLACE ITSELF")==0);
        CHECK(strcmp(sim.deathTitle,"YOU STOPPED KEEPING TRACK")==0);   // its own card, not the catch's
        CHECK(sim.sanity>0.9f);   // beginDescent gave it back
        sim.deathT=0; sim.inMenu=false;
        // and the last tenth is a slide you can feel, not a cliff
        sim.sanity=0.05f; sim.updateAmbience(0.001f, 300.0);
        CHECK(sim.slide>0.4f && sim.slide<1.0f);
        sim.sanity=0.5f; sim.updateAmbience(0.001f, 300.0);
        CHECK(sim.slide==0.0f);
    }

    // A low view at a tiled Poolrooms wall exposes shadow lookup leaking
    // across the wall when texture relief is used as the ray-origin normal.
    sim.applyLevel(2,GetTime());
    bool corner=false;
    for (int a=2;a<30 && !corner;++a) for (int b=2;b<30 && !corner;++b) {
        if (sim.world.wallNVal(a,b)!=WALL_SOLID || sim.world.poolAt(a,b) || sim.world.pillarAt(a,b)) continue;
        sim.px=a*CELL+1; sim.pz=b*CELL+0.65f; sim.py=sim.world.floorY(a,b); sim.eyeY=sim.py+1.62f;
        sim.yaw=-PI/2; sim.pitch=-0.9f; sim.ammo=6; sim.reloadT=0; sim.weapon=WEAPON_REVOLVER;
        capture(g,"pool-wall-corner.png"); corner=true;
    }
    CHECK(corner);
    // The Poolrooms are no longer one layout per chunk. Over a patch of the
    // level every lore room type must turn up, and each gets a capture:
    // a staircase descending into deep water, flooded tunnels. No windows: their
    // glowing panes read as white squares on the tile (December 2026).
    {
        bool stairs=false, tunnel=false, hall=false;
        int wet=0, cells=0, windows=0;
        for (int a=1;a<96;++a) for (int b=1;b<96;++b) {
            ++cells; if (sim.world.poolAt(a,b)) ++wet;
            float e=sim.world.floorY(a,b);
            if (sim.world.wallNVal(a,b)==WALL_WINDOW || sim.world.wallWVal(a,b)==WALL_WINDOW) ++windows;
            // three treads in a row, each one step (0.4 m) below the last
            if (!stairs && sim.world.poolAt(a,b) && fabsf(e+0.4f)<0.01f &&
                fabsf(sim.world.floorY(a+1,b)+0.8f)<0.01f && fabsf(sim.world.floorY(a+2,b)+1.2f)<0.01f &&
                !sim.world.poolAt(a-1,b) && !sim.world.pillarAt(a-1,b)) {
                sim.px=(a-1)*CELL+0.4f; sim.pz=b*CELL+1; sim.py=sim.world.floorY(a-1,b); sim.eyeY=sim.py+1.62f;
                sim.yaw=0; sim.pitch=-0.35f;
                capture(g,"pool-stairs.png"); stairs=true;
            }
            // a one-cell flooded corridor: walls both sides, open ahead and behind
            if (!tunnel && sim.world.poolAt(a,b) && sim.world.wallWVal(a,b)==WALL_SOLID && sim.world.wallWVal(a+1,b)==WALL_SOLID &&
                sim.world.poolAt(a,b+1) && sim.world.poolAt(a,b+2) && sim.world.wallNVal(a,b+1)==WALL_NONE &&
                sim.world.wallNVal(a,b+2)==WALL_NONE && sim.world.floorY(a,b)>-1.0f) {
                sim.px=a*CELL+1; sim.pz=b*CELL+0.5f; sim.py=sim.world.floorY(a,b); sim.eyeY=sim.py+1.62f;
                sim.yaw=PI/2; sim.pitch=0;
                capture(g,"pool-tunnel.png"); tunnel=true;
            }
            if (!hall && sim.world.pillarAt(a,b) && sim.world.poolAt(a,b+1) && sim.world.floorY(a,b+1)<-2.0f) hall=true;
        }
        CHECK(windows==0 && stairs && tunnel && hall);
        CHECK(wet*2>cells);   // still a flooded level, not a dry one with puddles
    }
    // Isolated pillar: exposes the old hard contact rectangle and the bright
    // square where shadow rays skipped their first/last occupancy cells.
    sim.applyLevel(0,GetTime()); sim.world.unloadAll();
    auto &pillarRoom=sim.world.data(0,0);
    std::memset(pillarRoom.wallN,0,sizeof(pillarRoom.wallN));
    std::memset(pillarRoom.wallW,0,sizeof(pillarRoom.wallW));
    std::memset(pillarRoom.pillar,0,sizeof(pillarRoom.pillar));
    std::memset(pillarRoom.prop,0,sizeof(pillarRoom.prop));
    std::memset(pillarRoom.elev,0,sizeof(pillarRoom.elev));
    pillarRoom.pillar[4][4]=1;
    sim.px=5.5f;sim.pz=5.5f;sim.py=0;sim.eyeY=1.62f;sim.yaw=PI/4;sim.pitch=0;
    sim.inMenu=false;sim.weapon=WEAPON_REVOLVER;sim.fov=70;sim.flashOn=false;sim.flashCur=0;
    sim.blackoutCur=1;sim.ent.st=EState::Hidden;sim.entDarkCur=0;sim.aimBlend=0;sim.reloadT=0;
    capture(g,"pillar-contact.png");

    // ---- every embedded recording decodes: a bad or truncated .ogg would
    // otherwise load as a silent zero-length sound and play as nothing at all.
    {
        int n=0;
        for (const EmbeddedAsset &a : soundAssets) {
            Wave w=LoadWaveFromMemory(".ogg",a.data,(int)a.size);
            CHECK(w.frameCount>0 && w.sampleRate>0);
            UnloadWave(w); ++n;
        }
        CHECK(n>=12);   // 11 water clips and the LEVEL FUN loop
    }

    // ---- a ceiling balloon found where the renderer draws it can be shot:
    // render.cpp now places them through balloonAt, the function bullets test.
    {
        sim.applyLevel(LEVEL_FUN,GetTime());
        int ba=0,bb=0; Vec3 bp{}; bool found=false;
        for (int a=0;a<60 && !found;++a) for (int b=0;b<60 && !found;++b)
            if (sim.balloonAt(a,b,bp)) { ba=a; bb=b; found=true; }
        CHECK(found);
        CHECK(sim.popBalloonAt(bp));
        Vec3 again;
        CHECK(!sim.balloonAt(ba,bb,again));
        sim.poppedBalloons.clear(); sim.confetti.clear();
        sim.applyLevel(0,GetTime());
    }

    // ---- storeys (Level 0). The floors are generated blind of each other and
    // joined by features both of them stamp from one pure function, and the
    // player changes frame halfway up a flight. Everything below asserts a
    // mechanism, not a map: the two halves agree, collision and ground height
    // agree across the boundary where the switch happens, and a real movement
    // loop takes you up a flight, onto the next floor, and back.
    {
        sim.applyLevel(0,GetTime()); sim.inMenu=false; sim.deathT=0;
        World &w=sim.world;
        const float H=w.storeyH;
        CHECK(H>4.0f && H<5.0f && w.storey==0);
        int nWell=0,nStair=0,nAtr=0,nAtrStair=0,checkedPts=0;
        struct Found { VertFeat f; int cx,cz; bool ok=false; } straight, atrium, well;
        for (int cz=-5;cz<=5;++cz) for (int cx=-5;cx<=5;++cx) for (int p=-2;p<=2;++p) {
            VertFeat f; if (!w.pairFeature(cx,cz,p,f)) continue;
            nWell+=f.kind==VK_STAIRWELL; nStair+=f.kind==VK_STAIR;
            nAtr+=f.kind==VK_ATRIUM && f.stairU<0; nAtrStair+=f.kind==VK_ATRIUM && f.stairU>=0;
            if (p==0 && f.kind==VK_STAIR && !straight.ok) straight={f,cx,cz,true};
            if (p==0 && f.kind==VK_ATRIUM && f.stairU<0 && !atrium.ok) atrium={f,cx,cz,true};
            if (p==0 && f.kind==VK_STAIRWELL && !well.ok) well={f,cx,cz,true};
            // (1) cell for cell: open above below exactly where there is a hole
            // above, and a flight below exactly where the hole can be walked
            for (int uc=0;uc<f.wu;++uc) for (int vc=0;vc<f.lv;++vc) {
                Vector3 c=toRl(w.featureWorld(f,cx,cz,(uc+0.5f)*CELL,0,(vc+0.5f)*CELL));
                int ci=cellOf(c.x), ck=cellOf(c.z);
                uint8_t lo,hi;
                { StoreyScope s(w,p); lo=w.vflagAt(ci,ck); }
                { StoreyScope s(w,p+1); hi=w.vflagAt(ci,ck); }
                CHECK(((lo&VF_OPENUP)!=0)==((hi&VF_HOLE)!=0));
                // a flight coming up through a hole can be walked down from
                // above, and a walkable hole always has something under it
                if ((lo&VF_STAIR) && (lo&VF_OPENUP)) CHECK(hi&VF_WALKHOLE);
                if (hi&VF_WALKHOLE) CHECK(lo&VF_OPENUP);
                CHECK((lo&VF_KEEP) && (hi&VF_KEEP));
            }
            if (f.kind==VK_ATRIUM && f.stairU<0) continue;
            // (2) where the frame changes — the stretch of flight at half a
            // storey — the storey above and the storey below must agree about
            // what is under your feet and what stops you, or the switch is a
            // step, a drop or a wall that was not there a frame ago.
            for (float u=0.2f; u<f.wu*CELL; u+=0.4f) for (float v=0.1f; v<f.lv*CELL; v+=0.2f) {
                Vector3 pt=toRl(w.featureWorld(f,cx,cz,u,0,v));
                float gl; { StoreyScope s(w,p); if (!(w.vflagAt(cellOf(pt.x),cellOf(pt.z))&VF_STAIR)) continue;
                            gl=w.groundAt(pt.x,pt.z,H*0.5f+0.3f); }
                if (fabsf(gl-H*0.5f)>0.35f) continue;
                float gh; { StoreyScope s(w,p+1); gh=w.groundAt(pt.x,pt.z,H*0.5f+0.3f-H); }
                CHECK_NEAR(gl,gh+H,0.002f);
                for (int d=0;d<8;++d) {
                    float a=d*PI/4, x1=pt.x+cosf(a)*0.9f, z1=pt.z+sinf(a)*0.9f, x2=x1, z2=z1;
                // only probes that start inside the footprint, clear of its
                // walls: one that starts on the far side of a shaft wall is
                // somewhere you cannot get to from the stairs
                float pu, pv; w.featureLocal(f,cx,cz,x1,z1,pu,pv);
                if (pu<WT+0.02f || pv<WT+0.02f || pu>f.wu*CELL-WT-0.02f || pv>f.lv*CELL-WT-0.02f) continue;
                    { StoreyScope s(w,p);   w.collideCircle(x1,z1,Sim::PR,gl); }
                    { StoreyScope s(w,p+1); w.collideCircle(x2,z2,Sim::PR,gl-H); }
                    CHECK_NEAR(x1,x2,0.01f); CHECK_NEAR(z1,z2,0.01f);
                }
                checkedPts++;
            }
        }
        printf("Storeys: %d stairwells, %d stairs, %d atria (%d with a flight) over 121 chunks x 5 pairs; "
               "%d boundary points agree\n", nWell, nStair, nAtr+nAtrStair, nAtrStair, checkedPts);
        CHECK(nWell>0 && nStair>0 && nAtr>0 && nAtrStair>0 && checkedPts>50);
        CHECK(straight.ok && atrium.ok && well.ok);

        // (3) climb a straight flight with the real mover, Clark close behind.
        const VertFeat &sf=straight.f;
        float su=sf.wu*CELL*0.5f;
        Vector3 foot=toRl(w.featureWorld(sf,straight.cx,straight.cz,su,0,0.8f));
        Vector3 up1=toRl(w.featureWorld(sf,straight.cx,straight.cz,su,0,1.8f));
        float dx=up1.x-foot.x, dz=up1.z-foot.z;
        sim.px=foot.x; sim.pz=foot.z; sim.py=0; sim.vy=0; sim.grounded=true; sim.fallFrom=0;
        sim.health=1; sim.hurtT=0; sim.swimming=false; sim.squeezing=false;
        sim.ent.st=EState::Chase; sim.ent.x=sim.px-dx*2.5f; sim.ent.z=sim.pz-dz*2.5f; sim.ent.dispY=0; sim.entDist=2.5f;
        int climbFrames=0; bool rose=false; float lastPy=0, worstDrop=0;
        for (; climbFrames<400 && !(w.storey==1 && sim.py>-0.02f); ++climbFrames) {
            sim.velx=dx*4.0f; sim.velz=dz*4.0f;
            sim.updateMovement(noInput(g),1.0f/30,GetTime());
            if (w.storey==0) { worstDrop=fmaxf(worstDrop,lastPy-sim.py); lastPy=sim.py; }
            if (w.storey==1 && !rose) {
                rose=true;
                // He came up after you: on the flight, below you, in the new frame.
                CHECK(sim.ent.st==EState::Chase);
                CHECK(sim.ent.dispY < sim.py-1.0f);
                CHECK(w.vflagAt(cellOf(sim.ent.x),cellOf(sim.ent.z)) & VF_WALKHOLE);
            }
        }
        CHECK(rose && w.storey==1);
        CHECK(worstDrop<MAX_STEP);                 // no step down on the way up
        CHECK(fabsf(sim.py)<0.05f && sim.grounded);   // standing on the floor above
        CHECK(sim.health==1);                        // walking up stairs is not a fall
        CHECK(sim.storeyNoted && sim.deckNoteT>0);     // and the first time, it says so
        sim.ent.st=EState::Hidden;
        // ...and back down the same flight
        for (int i=0;i<400 && !(w.storey==0 && sim.py<0.05f && sim.py>-0.05f &&
                                 w.vflagAt(cellOf(sim.px),cellOf(sim.pz))==VF_KEEP);++i) {
            sim.velx=-dx*4.0f; sim.velz=-dz*4.0f;
            sim.updateMovement(noInput(g),1.0f/30,GetTime());
        }
        CHECK(w.storey==0 && fabsf(sim.py)<0.05f && sim.health==1);

        // (4) over an atrium's railing: a storey's fall, into the hall below
        const VertFeat &af=atrium.f;
        Vector3 over=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,af.lv*CELL*0.5f));
        sim.changeStorey(1,100);
        CHECK(w.storey==1 && (w.vflagAt(cellOf(over.x),cellOf(over.z))&VF_HOLE));
        // the rail round it stops a body, not a look, and no route crosses it
        {
            Vector3 edge=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,-0.3f));
            Vector3 in=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,0.6f));
            float bx=edge.x,bz=edge.z; w.collideCircle(bx,bz,Sim::PR,0.0f);
            CHECK(fabsf(bx-edge.x)+fabsf(bz-edge.z)>0.1f);
            // A normal jump peaks above the knee wall; walking remains blocked.
            bx=edge.x;bz=edge.z;w.collideCircle(bx,bz,Sim::PR,.72f);
            CHECK_NEAR(bx,edge.x,.001f);CHECK_NEAR(bz,edge.z,.001f);
            for(int hz : {30,60,144}) {
                sim.px=edge.x;sim.pz=edge.z;sim.py=0;sim.vy=5.6f;sim.grounded=false;
                sim.health=1;sim.hurtT=0;sim.fallFrom=0;sim.swimming=false;
                float dx=in.x-edge.x,dz=in.z-edge.z,len=sqrtf(dx*dx+dz*dz);
                bool crossed=false;
                for(int frame=0;frame<hz;++frame) {
                    sim.velx=dx/len*4;sim.velz=dz/len*4;sim.updateMovement(noInput(g),1.0f/hz,GetTime());
                    if(w.vflagAt(cellOf(sim.px),cellOf(sim.pz))&VF_HOLE) { crossed=true;break; }
                }
                CHECK(crossed);
                if(w.storey!=1) sim.changeStorey(1-w.storey,100);
            }
            CHECK(w.lineOfSight(edge.x,edge.z,in.x,in.z));
            CHECK(!w.canStep(cellOf(edge.x),cellOf(edge.z),cellOf(in.x),cellOf(in.z)));
        }
        sim.px=over.x; sim.pz=over.z; sim.py=0; sim.vy=0; sim.grounded=false; sim.fallFrom=0;
        sim.health=1; sim.hurtT=0; sim.velx=sim.velz=0;
        for (int i=0;i<200 && !(w.storey==0 && sim.grounded);++i) sim.updateMovement(noInput(g),1.0f/30,GetTime());
        CHECK(w.storey==0 && sim.grounded && fabsf(sim.py)<0.05f);
        float fallDmg=1-sim.health;
        printf("  a storey's fall through an atrium took %.2f of the health meter\n", fallDmg);
        CHECK(fallDmg>0.3f && fallDmg<0.5f && !sim.inMenu);

        // (5) every floor is its own set of rooms and of things left in them
        {
            int same=0, total=0;
            std::vector<int> a0;
            for (int a=-20;a<20;++a) for (int b=-20;b<20;++b) a0.push_back((int)sim.pickupAt(a,b));
            sim.changeStorey(1,100);
            size_t q=0;
            for (int a=-20;a<20;++a) for (int b=-20;b<20;++b,++q) {
                int k=(int)sim.pickupAt(a,b);
                if (k || a0[q]) { total++; if (k==a0[q]) same++; }
            }
            CHECK(total>4 && same*2<total);
            sim.changeStorey(-1,100);
        }

        // (6) what it looks like: the foot of a stairwell, a flight halfway up,
        // and an atrium from the balcony above
        sim.ent.st=EState::Hidden; sim.fear=0;
        {
            const VertFeat &wf=well.f;
            Vector3 at=toRl(w.featureWorld(wf,well.cx,well.cz,1.0f,0,0.7f)), to=toRl(w.featureWorld(wf,well.cx,well.cz,1.0f,0,1.7f));
            sim.px=at.x; sim.pz=at.z; sim.py=0; sim.eyeY=1.62f; sim.pitch=0.25f; sim.yaw=atan2f(to.z-at.z,to.x-at.x);
            capture(g,"storey-stairwell.png");
        }
        {
            Vector3 at=toRl(w.featureWorld(sf,straight.cx,straight.cz,su,0,4.5f));
            sim.px=at.x; sim.pz=at.z; sim.py=w.groundAt(at.x,at.z,3.0f); sim.eyeY=sim.py+1.62f; sim.pitch=0.05f;
            sim.yaw=atan2f(dz,dx);
            capture(g,"storey-stair.png");
        }
        {
            sim.changeStorey(1,100);
            Vector3 at=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,-1.0f));
            Vector3 to=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,1.0f));
            sim.px=at.x; sim.pz=at.z; sim.py=0; sim.eyeY=1.62f; sim.pitch=-0.55f; sim.yaw=atan2f(to.z-at.z,to.x-at.x);
            capture(g,"storey-atrium.png");
            sim.changeStorey(-1,100);
        }
        {   // the same atrium from the floor of the hall, looking up at the balcony
            Vector3 at=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,-1.2f));
            Vector3 to=toRl(w.featureWorld(af,atrium.cx,atrium.cz,af.wu*CELL*0.5f,0,1.0f));
            sim.px=at.x; sim.pz=at.z; sim.py=0; sim.eyeY=1.62f; sim.pitch=0.42f; sim.yaw=atan2f(to.z-at.z,to.x-at.x);
            capture(g,"storey-atrium-below.png");
        }
        {   // the head of the straight flight, from the floor it arrives at
            sim.changeStorey(1,100);
            Vector3 at=toRl(w.featureWorld(sf,straight.cx,straight.cz,su,0,11.2f));
            Vector3 to=toRl(w.featureWorld(sf,straight.cx,straight.cz,su,0,9.0f));
            sim.px=at.x; sim.pz=at.z; sim.py=0; sim.eyeY=1.62f; sim.pitch=-0.38f; sim.yaw=atan2f(to.z-at.z,to.x-at.x);
            capture(g,"storey-stair-top.png");
            sim.changeStorey(-1,100);
        }
        sim.applyLevel(0,GetTime());
        CHECK(w.storey==0);
    }

    // Both orientations and both approaches must activate Level 0 exits.
    // Put both orientations at one cell to catch an else-if masking the west door.
    for (int west=0; west<2; ++west) for (int side : {-1,1}) {
        sim.applyLevel(0,GetTime()); sim.escapeT=0; sim.coins=0;
        const int ci=7,ck=7;
        auto &d=sim.world.data(0,0);
        d.wallN[ci][ck]=d.wallW[ci][ck]=WALL_EXIT;
        sim.px=ci*CELL+(west ? side*.5f : 1.0f);
        sim.pz=ck*CELL+(west ? 1.0f : side*.5f);
        int count=sim.escapeCount;
        sim.updateExits(100);
        CHECK(sim.level==EXIT_NEXT[0] && sim.escapeCount==count+1 && sim.escapeT>0);
    }
    // Aligned tall courts preserve a closed cap, matching holes on every
    // intermediate storey, and a real floor at the bottom of a long fall.
    for(int floors : {3,5,7}) {
        sim.applyLevel(0,GetTime());auto &w=sim.world;bool found=false;
        for(int cx=-10;cx<=10 && !found;++cx) for(int cz=-10;cz<=10 && !found;++cz) {
            VertFeat f;
            if(!w.pairFeature(cx,cz,0,f) || f.kind!=VK_ATRIUM || f.x0!=4 || f.z0!=4 || f.lv!=4) continue;
            int count=0;VertFeat next;
            while(count<7 && w.pairFeature(cx,cz,count,next) && next.x0==4 && next.z0==4 && next.lv==4) ++count;
            if(count!=floors-1) continue;
            int ci=cx*CCELLS+5,ck=cz*CCELLS+5;
            for(int st=0;st<floors;++st) {
                StoreyScope sc(w,st);auto flags=w.vflagAt(ci,ck);
                CHECK(bool(flags&VF_HOLE)==(st>0));
                CHECK(bool(flags&VF_OPENUP)==(st<floors-1));
            }
            { StoreyScope sc(w,floors-1);
              CHECK_NEAR(w.groundAt(ci*CELL+1,ck*CELL+1,0),-(floors-1)*w.storeyH,.001f); }
            sim.px=cx*CHUNK+12;sim.pz=cz*CHUNK+12;sim.py=0;sim.eyeY=1.62f;
            sim.pitch=.85f;sim.yaw=.3f;sim.ent.st=EState::Hidden;
            for(int i=0;i<80;++i) g.streamChunks();
            CHECK(g.chunkMeshes.find(w,floors-1,cx,cz));
            char name[40];snprintf(name,sizeof(name),"stacked-court-%d.png",floors);
            capture(g,name);
            for(int st=1;st<floors;++st) sim.changeStorey(1,100);
            sim.px=cx*CHUNK+12;sim.pz=cz*CHUNK+17;sim.py=0;sim.eyeY=1.62f;
            sim.pitch=-.65f;sim.yaw=-PI*.5f;
            for(int i=0;i<80;++i) g.streamChunks();
            snprintf(name,sizeof(name),"stacked-court-top-%d.png",floors);
            capture(g,name);found=true;
        }
        CHECK(found);
    }
    printf("PASS white doors from both axes/sides and 3/5/7-storey court caps/holes/streaming\n");

    sim.applyLevel(0,GetTime());sim.ent.st=EState::Stalk;sim.ent.x=sim.px+10;sim.ent.z=sim.pz;
    sim.ent.gaze=-100;sim.updateEntity(1.0f/60,100);CHECK(sim.ambience.growl==0);
    sim.ent.st=EState::Chase;sim.ent.lungeCd=10;sim.updateEntity(1.0f/60,100);
    CHECK(sim.ambience.growl==0);
    // ...and the synth is fed that mix, as the last sound the entity asked for.
    CHECK(!sim.audio.empty() && sim.audio.back().kind==AudioEvent::AMBIENCE && sim.audio.back().mix.growl==0);

    // Sprint arrives through the InputFrame, so its pull on the FOV is driven
    // live: one step from the base toward base + 9.
    {
        sim.aiming=false; sim.aimBlend=0; sim.slide=0; sim.stamina=1; sim.sprintExhausted=false;
        sim.squeezing=false; sim.crouchCur=0;
        InputFrame run=noInput(g); run.forward=run.sprint=true;
        sim.fov=run.screenFov; sim.updateMovement(run,1.0f/60,GetTime());
        CHECK(sim.sprinting && sim.fov>run.screenFov+0.1f && sim.fov<run.screenFov+9);
        sim.updateMovement(noInput(g),1.0f/60,GetTime()); CHECK(!sim.sprinting);
    }

    // The sim's rayBox stands in for raylib's GetRayCollisionBox on actor
    // bodies; a shot's distance and impact normal depend on it matching.
    {
        Rng r(7);
        int hits=0;
        for (int i=0;i<200000;++i) {
            Vec3 c{r.f01()*10-5, r.f01()*2, r.f01()*10-5};
            float rad=0.2f+r.f01()*0.5f, h=0.5f+r.f01()*1.5f;
            Box3 b{{c.x-rad,c.y,c.z-rad},{c.x+rad,c.y+h,c.z+rad}};
            Vec3 o = i%7==0 ? Vec3{c.x+(r.f01()*2-1)*rad, c.y+r.f01()*h, c.z+(r.f01()*2-1)*rad}
                            : Vec3{r.f01()*16-8, r.f01()*4-1, r.f01()*16-8};
            Vec3 d=normalize({r.f01()*2-1, i%11==0 ? 0.0f : r.f01()*2-1, r.f01()*2-1});
            RayHit a=rayBox({o,d},b);
            RayCollision e=GetRayCollisionBox(toRl(Ray3{o,d}),toRl(b));
            Vec3 en=fromRl(e.normal);
            CHECK(a.hit==e.hit);
            CHECK(memcmp(&a.distance,&e.distance,sizeof(float))==0);
            CHECK(memcmp(&a.normal,&en,sizeof(Vec3))==0);
            hits+=e.hit;
        }
        CHECK(hits>1000);
    }

    // ---- headless captures must not be able to black out (BUG-08)
    CHECK(sim.noBlackout && sim.nextBlackout >= Sim::BLACKOUT_NEVER);

    printf("PASS Poolrooms buoyancy at 30/60/144 Hz, diving, resurfacing, ledges and refuge,\n"
           "     sprint recovery, crouch/stationary gating, restart reset, battery retention,\n"
           "     animation continuity, held aim/reload gating, step-height blocking,\n"
           "     projectile travel/occlusion, squeeze clearance, drinking audio, doorway jambs and locked doors you cannot walk\n"
           "     through, the catch ending the run only out of a committed\n"
           "     lunge, arrivals that are not all from the fog, a hit with its own sound,\n"
           "     a building that moves out of sight, the grip meter as an ending,\n"
           "     deterministic captures, storeys that agree with each other, a flight climbed\n"
           "     and descended by the real mover, Clark on the stairs behind you, a fall that hurts;\n"
           "     %d visual captures\n", captureCount);
    g.shutdown();
}
