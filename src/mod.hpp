// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
void beforeMovement();      // call just before GTPlayer.LateUpdate
void beforeMovement(double now);
void modFrame();            // runs the whole mod for one frame, on the game's main thread
void modFrame(double now);  // the same, with the time given in seconds
