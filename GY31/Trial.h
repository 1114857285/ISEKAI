#pragma once

// Only linked by the portable GY31 build. No save data or engine objects cross
// from one match to another.
namespace isekai::trial {
enum class Match { Field, Attack, Defend, Trio, Count };
inline constexpr int count = static_cast<int>(Match::Count);
inline Match choice = Match::Field;
inline bool selecting = false;
inline bool siege() { return choice == Match::Attack || choice == Match::Defend; }
inline constexpr int replay = 41;
inline constexpr int choose = 42;
inline constexpr int unavailable = 43;
inline constexpr int victory = 44;
inline constexpr int defeat = 45;
inline int result = choose;
int playFromTitle();
void settle(bool defeated, bool withdrew);
void observe(bool playing, bool loading, unsigned allies, unsigned enemies);
}
