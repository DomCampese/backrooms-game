#pragma once
// The pictures in the item slots (Hud::drawSlots), 16 x 16, drawn as rectangles
// so they need no texture. Each letter is a colour in iconColour; a dot is clear.
#include "port/mesh_builder.h"   // Rgba

enum class Icon { Hand, Coin, Flare, Water, Deck, Revolver, Cigs, Key, Can, Count };

inline Rgba iconColour(char c) {
    switch (c) {
    case 'k': return { 26, 24, 22, 255 };
    case 'd': return { 84, 80, 74, 255 };
    case 'g': return { 142, 140, 134, 255 };
    case 'w': return { 232, 228, 214, 255 };
    case 'r': return { 206, 48, 36, 255 };
    case 'R': return { 138, 28, 24, 255 };
    case 'o': return { 255, 170, 60, 255 };
    case 'y': return { 236, 190, 84, 255 };
    case 'Y': return { 164, 118, 40, 255 };
    case 'b': return { 150, 92, 48, 255 };
    case 's': return { 224, 180, 144, 255 };
    case 'S': return { 168, 122, 92, 255 };
    case 'u': return { 96, 150, 206, 255 };
    default:  return { 0, 0, 0, 0 };
    }
}

inline const char *const *iconRows(Icon i) {
    static const char *const ICONS[(int)Icon::Count][16] = {
        { "......ss........", "......ss.ss.....", "...ss.ss.ss.....", "...ss.ss.ss.ss..",
          "...ss.ss.ss.ss..", "...ss.ss.ss.ss..", "...ssSssSssSss..", "...sssssssssss..",
          "ss.sssssssssss..", "sssssssssssssS..", ".ssssssssssssS..", "..sssssssssssS..",
          "...ssssssssSS...", "....sssssssS....", "....sssssssS....", "....SSSSSSSS...." },
        { "................", ".....yyyyyy.....", "...yyyyyyyyyy...", "..yyYYYYYYYYyy..",
          "..yYyyyyyyyyYy..", ".yyYyyyYYyyyYyY.", ".yYyyyYyyyyyyYyY", ".yYyyyyYYyyyyYyY",
          ".yYyyyyyyYyyyYyY", ".yyYyyyYYyyyYyYY", "..yYyyyyyyyyYyY.", "..yyYYYYYYYYyYY.",
          "...yyyyyyyyyYY..", ".....yyyyyYYY...", ".......YYYY.....", "................" },
        { "............o..o", ".............oo.", "...........o.wo.", "............kkoo",
          "...........wkk.o", "..........rwwk..", ".........rrrw...", "........rrrR....",
          ".......rrrR.....", "......rrrR......", ".....rrrR.......", "....rrrR........",
          "...rrrR.........", "..wrrR..........", "..wwR...........", "...w............" },
        { "................", "....gggggggg....", "...gwwwwwwwwg...", "...gddddddddg...",
          "...wwwwwwwwwg...", "...wuuuuuuuug...", "...wwwwwwwwwg...", "...wwwbbwwwwg...",
          "...wwbbbbwwwg...", "...wwbbbbbwwg...", "...wwwbbbwwwg...", "...wwwwwwwwwg...",
          "...wuuuuuuuug...", "...wwwwwwwwwg...", "....gggggggg....", "................" },
        { "................", "................", ".gggggggggggggg.", ".gwwwwwwwwwwwwg.",
          ".gwrrrrrrrrrrwg.", ".gwwwwwwwwwwwwg.", ".gkkkkkkkkkkkkd.", ".gkkwwkkkkwwkkd.",
          ".gkwkkwbbwkkwkd.", ".gkwkkwbbwkkwkd.", ".gkkwwkkkkwwkkd.", ".gkkkkkkkkkkkkd.",
          ".ggggggggggggdd.", ".ggdkdggggdkddd.", "..dddddddddddd..", "................" },
        { "................", "................", "w..........g....", "wgggggggggggd...",
          "gggggggdgdgggdd.", "ddddddgdgdgggg..", "....dggdgdgggd..", "......ddddgbb...",
          "......d.d.dbbb..", "......d..ddbbb..", ".......dd..bbbb.", "...........bbbb.",
          "............bbb.", "............bbb.", "................", "................" },
        { "....ww.ww.ww....", "....oo.oo.oo....", "....bb.bb.bb....", "....ww.ww.ww....",
          "...yyyyyyyyyy...", "...yyyyyyyyyY...", "...rrrrrrrrrR...", "...yyyyyyyyyY...",
          "...yyyYYYyyyY...", "...yyYyyyYyyY...", "...yyYyyyYyyY...", "...yyyYYYyyyY...",
          "...yyyyyyyyyY...", "...rrrrrrrrrR...", "...YYYYYYYYYY...", "................" },
        { "................", "................", "...yyyy.........", "..yyyyyy........",
          ".yyY..Yyy.......", ".yy....yyyyyyyy.", ".yy....yyyyyyyy.", ".yyY..YyYYYyYyY.",
          "..yyyyyY...y.y..", "...yyyY....y.y..", "...........Y.Y..", "................",
          "................", "................", "................", "................" },
        { "................", "......dddd......", "....ggkkkkgg....", "...gwggggggwg...",
          "...gddddddddg...", "...gggggggggd...", "....ggwggggd....", "....ggwgggd.....",
          "....ggwggggd....", "...gggggggggd...", "...ggwggggggd...", "...ggwggggggd...",
          "...ggwggggggd...", "...gggggggggd...", "....dddddddd....", "................" },
    };
    return ICONS[(int)i];
}
