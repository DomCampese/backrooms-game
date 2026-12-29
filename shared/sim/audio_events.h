#pragma once
#include <cstdint>

// The one-shot sounds the rules ask for. The platform holds the clips
// (game_audio.cpp); a count is the number of variants an event may pick from.
enum class Sfx : uint8_t {
    Step,             // 4: the player's footfalls and landings
    SplashIn,         // 3
    SplashOut,        // 3
    SwimStroke,       // 4
    Click,            // switches, pickups, the gun's action, the pause
    Scare, Win, FlareStrike, Shot, Hit, Kill, Pop, Heartbeat, TapeChime, Gulp, Groan,
    EntStep,          // 4: the hunter's footfalls
    EntStepThrough,   // 4
    StepConcrete,     // 4: player footsteps, Footing::Concrete (Step is Carpet)
    StepTile,         // 4: Footing::Tile
    StepWood,         // 4: Footing::Wood
    FarDoor,          // 3: Distant::Door (Level 0)
    FarClang,         // 3: Distant::Clang (Level 1)
    FarPop,           // 3: Distant::Pop (LEVEL FUN)
    FarBoom,          // 3: Distant::Boom (the theater)
    DoorShut,
    DoorKnock,
    MannequinStep,     // dedicated spatial footstep channel
    Hurt,             // the player taking a hit or a fall
    Vend,             // a snack machine: its spiral motor, the drop and the wrapper
    Whistle,          // the Usher's whistle: two blasts
    Gasp,             // surfacing short of breath
    Choke,            // 3: out of breath under water, one per DROWN_TICK
    FarJingle,        // 3: Distant::Jingle (the casino)
    SlotSpin,         // a slot machine's reels turning and stopping one by one
    SlotWin,          // coins rattling into a slot machine's tray
    Jackpot,          // a slot machine's jackpot bells
    Lighter,          // a lighter's wheel and flame, lighting a cigarette
    Drag,             // a drag on a cigarette: the paper crackling as it draws
    Exhale,           // breathing the smoke out
    Cough,            // 3: a smoker's cough, which the hunter hears (Sim::COUGH_NOISE)
    StepGrass,        // 4: Footing::Grass (Level 94)
    // The presents sit here, not at the end, so this branch and the open ones
    // that append do not touch the same line. Nothing after them plays in
    // walk-l0-l2.trace, so the renumbering leaves its audioHash unchanged.
    GiftOpen,         // wrapping paper torn off a present (Sim::openPresent)
    JackInBox,        // a jack-in-the-box: a crank tune, then the spring and a squeak
    CoinDrop,         // a tossed doubloon landing (Sim::updateTossedCoins)
    Shutter,          // 3: a camera's shutter and film advance, one per Animation pose (Level 94)
    // Here, not at the end, so this branch and the open ones that append do
    // not touch the same line. Nothing after it plays in walk-l0-l2.trace.
    GlassBreak,       // a window pane smashed: the Animation breaking into a house (Sim::updateSiege)
    Shush,            // the theater's audience hushing the player in a dark shot (Sim::updateAudience)
    Cackle,           // the Animation's laugh as it starts a chase: a cartoon laugh on warped film
    HoldBreath,       // a quick breath in through the mouth, held (Sim::holdingBreath)
    // Here, not at the end, so this branch and the open ones that append or
    // insert elsewhere do not touch the same line. Nothing after HoldBreath
    // plays in walk-l0-l2.trace.
    NotePaper,        // a note pinned to a wall taken in hand and unfolded (Sim::readNote)
    LightSwitch,      // a wall light switch flipped (Sim::flipSwitch)
    // The tiles sit here, not at the end, so this branch and the open ones that
    // append do not touch the same line. Nothing after them plays in
    // walk-l0-l2.trace.
    TileCreak,        // a ceiling board working loose: creaks and grit (Sim::dropTile)
    TileCrash,        // 2: a ceiling board landing and breaking (Sim::updateTiles)
    // The drains sit here, not at the end, so this branch and the open ones
    // that append do not touch the same line. Nothing after them plays in
    // walk-l0-l2.trace, so the renumbering leaves its audioHash unchanged.
    DrainRun,         // 2: a running pool drain: water rushing and bubbling (Sim::updateDrains)
    DrainStart,       // a pool drain's valve opening: a steel clunk and the rush rising
    // The mantrap's snap sits here, not at the end, so this branch and the
    // open ones that append do not touch the same line. Nothing after it plays
    // in walk-l0-l2.trace.
    TrapSnap,         // a steel mantrap's jaws closing (Sim::springTrap)
    MothFlutter,      // a swarm of moths: wingbeats and soft knocks on a tube (Sim::updateMoths)
    PhoneRing,        // one burst of a wall phone's bells (Sim::updatePhone)
    PhoneVoice,       // an answered phone: the handset lifted, a voice down the line, the line going dead
    // Here, not at the end, so this branch and the open ones that append do
    // not touch the same line. Nothing after it plays in walk-l0-l2.trace.
    Squawk,           // 3: Clark's parrot screeching (Sim::parrotSquawk)
    // The vents sit here, not at the end, so this branch and the open ones
    // that insert after TrapSnap and CanSet do not touch the same lines.
    // Nothing after Squawk plays in walk-l0-l2.trace.
    VentGrate,        // a duct grille lifted off or pushed out (Sim::enterVent, updateVents)
    VentCrawl,        // 2: a knee or hand on a sheet-steel duct while crawling (Sim::updateVents)
    // The lift's two sit here, not at the end, so this branch and the open ones
    // that append do not touch the same line. Nothing after them plays in
    // walk-l0-l2.trace, so the renumbering leaves its audioHash unchanged.
    LiftCall,         // a lift's call button pressed and its motor starting (Sim::callLift)
    LiftDing,         // a lift arriving: a two-note chime and the doors rolling open (Sim::updateLift)
    // The cans sit here, not at the end, so this branch and the open ones that
    // append do not touch the same line. Nothing after them plays in
    // walk-l0-l2.trace.
    CanKick,          // 2: an empty can knocked over, bouncing and rolling (Sim::knockCan)
    CanSet,           // an empty can stood on the floor (Sim::setCan)
    // Here, not at the end, so this branch and the open ones that append do
    // not touch the same line. Nothing after it plays in walk-l0-l2.trace.
    LurkPulse,        // the Poolrooms' lurker nearby: a low throb and bubbles (Sim::updateLurker)
    AshTap,           // a finger tapping a cigarette, and the ash coming off (Sim::Smoke::flickT)
    LighterSpark,     // a lighter's flint wheel striking a spark that does not catch
    GlassStep,        // a footstep on fallen tube glass (Sim::updateGait); before Breaker so open PRs' appends do not conflict
    Breaker,          // a breaker panel's main switch thrown (Sim::throwBreaker)
    RouletteSpin,     // a roulette ball circling the wheel and dropping into a pocket (Sim::betRoulette)
    AtmBeep,          // an ATM's keypad: a deposit, or (pitched down) a refusal (Sim::useAtm)
    AtmCash,          // an ATM counting doubloons out into its tray (Sim::useAtm)
    // A district's landmark machine (Sim::updateLandmarks), one per District.
    LandmarkPrinter,  // 2: a teleprinter chattering out a line; 1 ends with the carriage return and bell
    LandmarkClock,    // 2: a long-case clock's tick and tock; 1 strikes the hour over them
    LandmarkFan,      // 2: an air handler's fan and rattling panel, alternated so they overlap
    LandmarkEngine,   // 2: a diesel generator's beat, alternated so they overlap
    Pant,             // 3: one breath in and out, after a sprint (Sim::updatePanting)
    HunterAlert,      // 2: the hunter's sniff and grunt as his suspicion rises (Sim::stalkSuspicion)
};

// What the ambience synth (audio.cpp) chases. The rules write each field where
// they decide it; the synth reads a copy when an AMBIENCE event plays.
struct AmbienceMix {
    float hum = 1.0f;          // ducks the whole bed: a blackout, the Manila Room
    float growl = 0.0f;
    float hiss = 0.0f;         // the loudest burning flare
    float whisper = 0.0f;
    float humLevel = 1.0f;     // this level's share of the fluorescent hum
    float droneLevel = 0.0f;   // ...and of Level 1's drone
    float panel = 0.0f;        // how directly overhead a live fitting is, 0..1
    float space = 0.25f;       // how big the room sounds: 0 corridor .. 1 hall
    float film = 0.0f;         // the theater: the soundtrack of the film in the auditorium the player is in, 0..1
};

// The looping recordings, by what the player is in.
struct LoopCue {
    bool underwater = false;   // head under water in the Poolrooms
    bool party = false;        // on LEVEL FUN
    bool partyStopped = false; // ...and its music is stopped (Sim::music)
    float exit = 0, exitPan = 0;   // the nearest exit's tone: level 0..1, bearing -1 left .. +1 right
};

// One thing for the platform to do with sound, in the order the rules did it.
struct AudioEvent {
    enum Kind : uint8_t {
        PLAY,         // start a one-shot
        VOICE,        // keep the tape voice running at `pan` and `volume`, restarting it if it ended
        VOICE_STOP,
        LOOPS,        // feed the looping recordings for `dt` seconds
        AMBIENCE,     // hand the synth `mix` and let it fill its buffers
    };
    // A clip keeps its pitch, volume and pan between plays, so a PLAY changes
    // only the properties flagged here.
    enum : uint8_t { SET_PITCH = 1, SET_VOLUME = 2, SET_PAN = 4 };

    Kind kind = PLAY;
    Sfx sfx = Sfx::Click;
    uint8_t variant = 0;
    uint8_t set = 0;
    float pitch = 1.0f, volume = 1.0f;
    float pan = 0.0f;          // bearing: -1 left, 0 centre, +1 right (sfx.h panFor)
    float dt = 0.0f;           // LOOPS
    LoopCue loops;             // LOOPS
    AmbienceMix mix;           // AMBIENCE

    AudioEvent &atPitch(float p) { pitch = p; set |= SET_PITCH; return *this; }
    AudioEvent &atVolume(float v) { volume = v; set |= SET_VOLUME; return *this; }
    AudioEvent &atPan(float bearing) { pan = bearing; set |= SET_PAN; return *this; }
};
