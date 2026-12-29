// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
void beforeMovement();      // call just before GTPlayer.LateUpdate
void beforeMovement(double now);
void modFrame();            // runs the whole mod for one frame, on the game's main thread
void beforeRig();           // just before the game poses your monkey, and just after
void afterRig();
void modFrame(double now);  // the same, with the time given in seconds
