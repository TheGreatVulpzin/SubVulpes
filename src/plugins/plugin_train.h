#ifndef SV_PLUGIN_TRAIN_H
#define SV_PLUGIN_TRAIN_H

#include "sv_plugin.h"

/* The target speed of a locomotive. thr is the value that the game computed. The function gives the value that a plugin set with
 * train_speed, or thr when no plugin set one. The locomotive code calls it once for each tick. */
float sv_train_throttle(int obj, float thr);

/* The wheels of a locomotive touched a track piece in this tick. objecttrainsimulation calls it. */
void sv_train_contact(int obj);

/* The ticks since the wheels of a locomotive last touched a track piece. 0 when the host has not seen a contact yet. */
int sv_train_off_track_ticks(int obj);

/* 1 when a locomotive has left the track: no contact for SV_TRAIN_DERAIL_TICKS ticks, or the locomotive lies on its side. */
int sv_train_derailed(int obj);

/* Ends the speed settings of a plugin that stops. */
void sv_train_release(SvOwner owner);

#endif
