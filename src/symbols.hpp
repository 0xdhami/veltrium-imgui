#pragma once

namespace veltrium {

enum class Symbol {
    Youtube, Discord, Telegram, Legit, Rage, Anti, Visuals, World, Misc, Players,
    Keybinds, Lineups, Activity, Configs, Settings, Reset, Check, Close, Down, Left,
    Right, Plus, Trash, Save, Search, Eye, Lock, User, Clock, Mouse, Info, Count
};

// Symbols.ttf uses a private range for the ff0l Remix Icon 4.9 subset.
inline constexpr unsigned short symbolCodes[]{
    0xe000, 0xe001, 0xe002, 0xe003, 0xe004, 0xe005, 0xe006, 0xe007,
    0xe008, 0xe009, 0xe00a, 0xe00b, 0xe00c, 0xe00d, 0xe00e, 0xe00f,
    0xe010, 0xe011, 0xe012, 0xe013, 0xe014, 0xe015, 0xe016, 0xe017,
    0xe018, 0xe019, 0xe01a, 0xe01b, 0xe01c, 0xe01d, 0xe01e,
};
static_assert(sizeof(symbolCodes)/sizeof(symbolCodes[0]) == static_cast<unsigned>(Symbol::Count));

} // namespace veltrium
