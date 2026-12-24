// SPDX-License-Identifier: MIT
// Keyboard and mouse on the PC: what each action is in the game (a button of the
// console's controller) and the key that does it, which the player can change on the
// start screen. The first keys are those the 2008 PC version came with, where they are
// known (reviews of the time against the console manual's list of controls).
#pragma once
#include "../boot_probe/wos_frames.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace wos_keys {

// XINPUT button bits, and above them what is not a button.
enum : unsigned {
  kLeftTrigger = 1u << 16, kRightTrigger = 1u << 17,
  kForward = 1u << 18, kBack = 1u << 19, kLeft = 1u << 20, kRight = 1u << 21,
  kLookUp = 1u << 22, kLookDown = 1u << 23, kLookLeft = 1u << 24, kLookRight = 1u << 25,
};
struct Action {
  const char* id;      // in the settings file
  const char* label;   // shown (UTF-8)
  const char* button;  // of the controller, shown beside it
  unsigned does;
  int key;             // the first one: a virtual key; 1, 2, 4, 5, 6 are the mouse's buttons
};
constexpr Action kActions[] = {
    {"forward", "Andar para a frente", "analógico esquerdo", kForward, 'W'},
    {"back", "Andar para trás", "analógico esquerdo", kBack, 'S'},
    {"left", "Andar para a esquerda", "analógico esquerdo", kLeft, 'A'},
    {"right", "Andar para a direita", "analógico esquerdo", kRight, 'D'},
    {"jump", "Pular / impulso no balanço / confirmar", "A", 0x1000, 0x20 /* space */},
    {"attack", "Atacar / ação / conversar", "X", 0x4000, 1 /* left button */},
    {"swing", "Balançar na teia (segurar) / impulso de teia (tocar)", "RT", kRightTrigger, 2 /* right button */},
    {"strike", "Web-Strike (ataque com teia)", "Y", 0x8000, 'C'},
    {"shot", "Atirar teia / agarrar / voltar no menu", "B", 0x2000, 'Z'},
    {"block", "Bloquear / andar na parede", "RB", 0x0200, 'Q'},
    {"sprint", "Correr na parede / subir pela teia", "LB", 0x0100, 'E'},
    {"sense", "Sentido aranha (segurar) / mirar (tocar)", "LT", kLeftTrigger, 0x09 /* tab */},
    {"suit", "Trocar de traje", "L3", 0x0040, 0x14 /* caps lock */},
    {"center", "Centralizar a câmera", "R3", 0x0080, 4 /* middle button */},
    {"up", "Direcional para cima", "direcional", 0x0001, 0x26},
    {"down", "Direcional para baixo", "direcional", 0x0002, 0x28},
    {"dleft", "Direcional para a esquerda", "direcional", 0x0004, 0x25},
    {"dright", "Direcional para a direita", "direcional", 0x0008, 0x27},
    {"pause", "Pausar", "Start", 0x0010, 0x1B /* escape */},
    {"map", "Mapa", "Back", 0x0020, 'M'},
    {"lookup", "Câmera para cima (sem o mouse)", "analógico direito", kLookUp, 'I'},
    {"lookdown", "Câmera para baixo (sem o mouse)", "analógico direito", kLookDown, 'K'},
    {"lookleft", "Câmera para a esquerda (sem o mouse)", "analógico direito", kLookLeft, 'J'},
    {"lookright", "Câmera para a direita (sem o mouse)", "analógico direito", kLookRight, 'L'},
};
constexpr std::size_t kCount = sizeof kActions / sizeof kActions[0];
using Keys = std::array<int, kCount>;

inline Keys first_keys() {
  Keys k{};
  for (std::size_t i = 0; i < kCount; ++i) k[i] = kActions[i].key;
  return k;
}
// Gives `key` to an action; the one that had it gets this one's old key.
inline void bind(Keys& keys, std::size_t action, int key) {
  for (int& k : keys)
    if (k == key) k = keys[action];
  keys[action] = key;
}
// Adds what is held down to what the controller says, so both can be used at once.
template <class Down>
void add_to_pad(const Keys& keys, Down down, WosPad& pad) {
  unsigned on = 0;
  bool enter_free = true;
  for (std::size_t i = 0; i < kCount; ++i) {
    if (down(keys[i])) on |= kActions[i].does;
    enter_free = enter_free && keys[i] != 0x0D;
  }
  if (enter_free && down(0x0D)) on |= 0x0010u;  // "press START"
  pad.buttons |= static_cast<std::uint16_t>(on & 0xFFFFu);
  if (on & kLeftTrigger) pad.left_trigger = 255;
  if (on & kRightTrigger) pad.right_trigger = 255;
  auto stick = [on](unsigned low, unsigned high, std::int16_t& to) {
    if (on & (low | high)) to = std::int16_t((on & high ? 32767 : 0) - (on & low ? 32767 : 0));
  };
  stick(kLeft, kRight, pad.lx);
  stick(kBack, kForward, pad.ly);
  stick(kLookLeft, kLookRight, pad.rx);
  stick(kLookDown, kLookUp, pad.ry);
}

}  // namespace wos_keys
