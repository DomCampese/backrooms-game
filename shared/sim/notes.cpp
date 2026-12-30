// Notes pinned to walls, on every level. Where one is, is a hash of a bare
// solid edge (core's wallEdgeBare) with pickupSalt, so the notes move with the
// visit and the storey as the loose items do. Each is a hint about one of the
// level's rules, from that level's list below. The use key shows it; the first
// read of each in a visit gives NOTE_SANITY.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>

namespace {

struct NoteText { const char *line[4]; };

// Every line states a rule the sim has. A rule that changes changes its note.
const NoteText NOTES_L0[] = {
    { { "if he's on the other side of a door, shut it", "and hold it. he shoves. you lose your wind each time.",
        "he gives up after a few.", "" } },
    { { "the boxes are the only cover on this floor.", "crouch beside them and keep still.",
        "he walks right past.", "" } },
    { { "when he loses you he stops, then runs the way you were going.", "don't be there. crouch and go off to the side.",
        "he doesn't look behind him.", "" } },
    { { "when he's searching close by, hold your breath.", "let it out too late and you gasp. he hears that.", "", "" } },
    { { "the phones ring. answer them.", "the voice tells you where the nearest exit is.",
        "someone chalks an arrow by the phone.", "" } },
    { { "not every ring is the voice.", "if it rings fast and stops halfway through,",
        "leave it. that one is him.", "" } },
    { { "if a ceiling tile creaks, move.", "one step is enough. the crash brings him to look.", "", "" } },
    { { "watch the carpet. there are traps in it.", "crouch and you can set one off from a step away.",
        "jump and you clear it.", "" } },
    { { "throw a coin and he goes to see what it was.", "it doesn't work once he's seen you.", "", "" } },
    { { "if you're bleeding he follows the drops.", "almond water stops the bleeding.", "", "" } },
    { { "the parrot is his. if it sees you it screams for him.", "shoot it, or throw a coin near it.",
        "it goes after the coin.", "" } },
    { { "he carries a lantern.", "if light comes round a corner, go the other way.", "", "" } },
    { { "he has a pistol. if he stops and aims,", "get out of his sight.",
        "far off, a sprint makes the ball miss.", "" } },
    { { "glass under the dead lights. walk on it and he hears.", "crouch and it's quiet.", "", "" } },
    { { "every level has a way on. listen for the tone.", "walk through it and you go deeper.",
        "the last level's exits lead out.", "" } },
    { { "don't stay on one level.", "after a minute he comes back sooner and sooner.",
        "deeper down it gets worse faster.", "" } },
    { { "the breaker panels cut the lights for half a minute.", "he sees less in the dark.",
        "so do you.", "" } },
    { { "the cash machines sell supplies.", "each one sells one thing.",
        "almond water, batteries, flares, tapes.", "the rare one sells a key." } },
    { { "with a key, crouch at a door and lock it.", "he can't open a locked door.", "", "" } },
    { { "a bullet puts a light out. it does not come back on.", "the glass it drops crunches.",
        "he sees less in the dark.", "" } },
};

const NoteText NOTES_L1[] = {
    { { "the smiling one won't come into the light.", "stand under a working lamp and wait.",
        "when the power goes, it can.", "" } },
    { { "the crates move when the lights go out.", "open the ones you find. some have water.", "", "" } },
    { { "the lifts work. press the button and stay by the doors.", "it takes you somewhere else,",
        "and the smiling one loses you for a while.", "" } },
    { { "the phones ring here too. answer them.", "a fast ring with gaps in it is not the voice.", "", "" } },
    { { "the drink machines take three coins.", "", "", "" } },
    { { "the breaker panels cut the lights.", "think about what that does to the smiling one", "before you do it.", "" } },
    { { "when it's searching close by, hold your breath.", "let it out too late and you gasp.", "", "" } },
    { { "glass under the dead lights. crouch to cross it quietly.", "", "", "" } },
    { { "the cash machines sell supplies", "for doubloons. spend them.", "", "" } },
    { { "sometimes the power is already out when you come in.", "it stays out a long time.",
        "find a breaker panel and turn it back on.", "" } },
    { { "don't shoot the lamps.", "a broken one never comes back on,", "and the smiling one walks right in.", "" } },
};

const NoteText NOTES_L2[] = {
    { { "the deep pools have coins on the bottom.", "you can only stay under so long.",
        "come up before the air runs out.", "" } },
    { { "the drains switch on and off.", "if one starts pulling you down,",
        "swim straight away from it.", "" } },
    { { "you can drown here. watch your breath.", "", "", "" } },
    { { "the cash machines sell supplies", "for doubloons. spend them.", "", "" } },
};

const NoteText NOTES_FUN[] = {
    { { "when the music stops, stop.", "don't move at all until it starts again.",
        "it comes for anything that moves.", "" } },
    { { "the music covers your steps while it plays.", "", "", "" } },
    { { "the presents by the tables. some have coins.", "some have a clown on a spring,",
        "and then it comes.", "" } },
    { { "the breaker panels cut the lights for half a minute.", "", "", "" } },
    { { "the cash machines sell supplies", "for doubloons. spend them.", "", "" } },
};

const NoteText NOTES_THEATER[] = {
    { { "in a loud scene your steps don't carry.", "in a quiet one they do.", "", "" } },
    { { "when the screen goes dark, the audience turns round.", "be crouched before they see you,",
        "or they shush you and everything hears it.", "" } },
    { { "the usher whistles for the smiling one.", "give it a coin and it looks the other way",
        "for a minute.", "" } },
    { { "behind the screen there's a walkway.", "someone left a tape in the middle of it.", "", "" } },
    { { "the snack machines cost two.", "they fix you right up.", "", "" } },
    { { "the smiling one won't come into the light.", "", "", "" } },
    { { "the cash machines sell supplies", "for doubloons. spend them.", "", "" } },
};

const NoteText NOTES_CASINO[] = {
    { { "the jackpot bells bring it.", "win quietly or don't win.", "", "" } },
    { { "the machines pay back less than you put in.", "", "", "" } },
    { { "one cash machine in ten sells a key.", "it costs three doubloons.", "", "" } },
    { { "the cigarettes only work in here.", "the last one in the pack is lucky.", "", "" } },
    { { "it won't come into the light.", "", "", "" } },
    { { "blackjack: the dealer stands on seventeen.", "", "", "" } },
};

const NoteText NOTES_MOTION[] = {
    { { "get inside before dark. they can't follow you in.", "not at first.",
        "after a while they try the windows. then go.", "" } },
    { { "if there's a bed, sleep. the night goes by.", "", "", "" } },
    { { "the trucks have almond water. one can each.", "", "", "" } },
    { { "they don't come out while the sun is up.", "", "", "" } },
    { { "the cash machines sell supplies", "for doubloons. spend them.", "", "" } },
};

template <int N> constexpr int countOf(const NoteText (&)[N]) { return N; }

const NoteText *notesFor(int level, int &n) {
    switch (level) {
    case 0:         n = countOf(NOTES_L0);      return NOTES_L0;
    case 1:         n = countOf(NOTES_L1);      return NOTES_L1;
    case 2:         n = countOf(NOTES_L2);      return NOTES_L2;
    case LEVEL_FUN: n = countOf(NOTES_FUN);     return NOTES_FUN;
    case THEATER:   n = countOf(NOTES_THEATER); return NOTES_THEATER;
    case CASINO:    n = countOf(NOTES_CASINO);  return NOTES_CASINO;
    case MOTION:    n = countOf(NOTES_MOTION);  return NOTES_MOTION;
    default:        n = 0;                      return nullptr;
    }
}

} // namespace

int wallNoteCount(int level) {
    int n;
    notesFor(level, n);
    return n;
}

const char *wallNoteLine(int level, int text, int line) {
    int n;
    const NoteText *t = notesFor(level, n);
    if (!t || text < 0 || text >= n || line < 0 || line > 3) return "";
    return t[text].line[line];
}

// One bare solid edge in this many. The levels have very different numbers of
// walls; each rate gives about one note in two chunks (measured over 64
// chunks at seeds 1337, 7 and 99).
uint32_t Sim::noteRate(int lv) {
    static const uint32_t RATE[NLEVELS] = { 120, 100, 14, 160, 36, 55, 11 };
    return lv >= 0 && lv < NLEVELS ? RATE[lv] : 0;
}

bool Sim::wallNoteAt(int gi, int gk, bool west, WallNote &out) {
    const uint32_t rate = noteRate(level);
    if (rate == 0 || wallNoteCount(level) == 0) return false;
    const uint32_t h = ih((uint32_t)gi, (uint32_t)gk, pickupSalt() ^ (west ? 0x4E07u : 0x4E08u));
    if (h % rate != 0) return false;
    if (!wallEdgeBare(world, gi, gk, west)) return false;
    const bool plus = (h & 32) != 0;
    int ci = gi, ck = gk;
    if (!plus) (west ? ci : ck) -= 1;
    if (!cellHasFloor(world, ci, ck) || world.propAt(ci, ck) != PROP_NONE || world.pillarAt(ci, ck)
        || world.poolAt(ci, ck))
        return false;
    if (level == MOTION && !world.indoors(ci, ck)) return false;   // a house's outside has its clapboards
    int u, v;
    if (world.audAt(ci, ck, u, v)) return false;   // not on an auditorium's 8 m walls
    const float floor = world.floorY(ci, ck);
    const float along = CELL * (0.2f + 0.025f * (float)((h >> 8) % 7));   // clear of the ATM at 0.65
    const float y = floor + NOTE_Y + 0.03f * ((float)((h >> 12) % 5) - 2.0f);
    const float sgn = plus ? 1.0f : -1.0f;
    const float ex = gi * CELL, ez = gk * CELL;
    out.pos = west ? Vec3{ ex + sgn * WT, y, ez + along } : Vec3{ ex + along, y, ez + sgn * WT };
    out.normal = west ? Vec3{ sgn, 0, 0 } : Vec3{ 0, 0, sgn };
    out.floor = floor;
    out.gi = gi;
    out.gk = gk;
    out.west = west;
    out.text = (int)((h >> 16) % (uint32_t)wallNoteCount(level));
    return true;
}

bool Sim::noteInReach(WallNote &out) {
    const int pci = cellOf(px), pck = cellOf(pz);
    float nearest = NOTE_REACH;
    bool found = false;
    const float fx = portableCos(yaw), fz = portableSin(yaw);
    for (int a = pci - 1; a <= pci + 2; a++) for (int b = pck - 1; b <= pck + 2; b++)
        for (int west = 0; west < 2; west++) {
            WallNote n;
            if (!wallNoteAt(a, b, west != 0, n)) continue;
            if (fabsf(py - n.floor) > 1.0f) continue;   // not from the storey above or below
            const float dx = px - n.pos.x, dz = pz - n.pos.z;
            if (dx * n.normal.x + dz * n.normal.z <= 0.0f) continue;   // behind the wall
            const float d = sqrtf(dx * dx + dz * dz);
            if (d >= nearest) continue;
            // Facing it, within 60 degrees: a note beside a doorway does not
            // take the use key from the door unless the player looks at it.
            if (-(fx * dx + fz * dz) < 0.5f * d) continue;
            nearest = d;
            out = n;
            found = true;
        }
    return found;
}

void Sim::readNote(const WallNote &n) {
    // A second press at the note on screen puts it away.
    if (reading.t > 0.4f && reading.level == level && reading.text == n.text
        && fabsf(reading.x - n.pos.x) < 0.01f && fabsf(reading.z - n.pos.z) < 0.01f) {
        reading.t = 0.4f;
        play(Sfx::NotePaper).atPitch(1.15f).atVolume(0.6f);
        return;
    }
    reading.t = NOTE_SHOW;
    reading.level = level;
    reading.text = n.text;
    reading.x = n.pos.x;
    reading.z = n.pos.z;
    play(Sfx::NotePaper);
    if (notesSeen.insert(noteKey(n)).second) sanity = fminf(1.0f, sanity + NOTE_SANITY);
}

void Sim::updateNotes(float dt) {
    if (noteEntry != levelEntries) {
        noteEntry = levelEntries;
        notesSeen.clear();
        reading.t = 0;
    }
    reading.t = fmaxf(0.0f, reading.t - dt);
    // Walking away from it, or a death, fades it out over 0.4 s.
    if (reading.t > 0.4f && (deathT > 0 || reading.level != level
        || portableHypot(px - reading.x, pz - reading.z) > NOTE_LEAVE))
        reading.t = 0.4f;
    WallNote n;
    noteNear = !inMenu && deathT <= 0 && noteInReach(n);
    noteNearRead = noteNear && notesSeen.count(noteKey(n)) != 0;
}
