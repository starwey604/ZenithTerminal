// Private Raylib yard protocol carried in BUAA custom byte blocks.
// A camera command is tag + KeyboardMouseControl protobuf (WASD, dx, dy only).
#pragma once
namespace zenith::yard {
inline constexpr char tag[] = "Zenith/RaylibCamera/1:";
}
