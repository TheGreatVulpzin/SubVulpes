/* The simulation of objects and vehicles. See vehicles.c, wheels.c and objects.c. */
#ifndef SR_OBJECTS_H
#define SR_OBJECTS_H

#include "sr_math.h"
#include "bonds.h"
#include "sr_runtime.h"
#include "sr_types.h"

/* The most objects that the server uses now (object_create.c). */
extern int sr_object_limit;
int createobject(int type, const vec3 *pos, const vec3 *vel, const vec3 rot[3], int color);
int createvehicle(int type, const vec3 *pos, vec3 rot[3]);

void objectsimulation(void);
void objecttimetolive(void);
int object_translate(int obj, const vec3 *delta);
void applydamageobject(int obj, int damage);

void objectsimulation_car(int obj);
void objectsimulation_heli(int obj);
void objecttrainsimulation(int obj);
void object_rotorsimulation(int obj);
void objectenginesimulation2(void);
float getenginetorque2(int obj);
void addobjectrotation(int obj, const vec3 *center, const vec3 *axis, float k);

void objectwheelsimulation2(void);
void getobjectrotation3(vec3 *out, int obj);
void objectwheelcollision(int obj, int wheel);
void objectwheelcollision2(int obj, int body);

/* Normalize a vector and return its length. A vector of length 0 gives (0 0 0). The sums and
 * the rounding points are fixed: the result must stay bit exact. */
static __inline float object_normalize(vec3 *out, const vec3 *in)
{
  float len2 = (float)((in->y * in->y + in->x * in->x) + in->z * in->z);
  float s = (float)x87_sqrt(len2);
  if (s == 0.0) {
    out->x = 0.0f;
    out->y = 0.0f;
    out->z = 0.0f;
  } else {
    float inv = (float)(1.0 / s);
    out->x = (float)(inv * in->x);
    out->y = (float)(inv * in->y);
    out->z = (float)(inv * in->z);
  }
  return s;
}

/* Add a contact bond of the given type for a particle. The stretch is at most 0.25. The caller
 * sets the friction and the surface velocity. */
static __inline Bond *contact_bond(int type, int particle, const float n[3], float rest, float stiffness,
                                  float damping)
{
  Bond *b;

  if (!bonds_available(1))
    return NULL;
  b = &sr_bonds[sr_numofbonds];

  b->type = type;
  b->particle_a = particle;
  b->rest_length = rest;
  if (0.25 < rest)
    b->rest_length = 0.25f;
  b->stiffness = stiffness;
  b->damping = damping;
  b->mode = 0;
  b->normal.x = n[0];
  b->normal.y = n[1];
  b->normal.z = n[2];
  sr_numofbonds++;
  return b;
}

#endif /* SR_OBJECTS_H */
