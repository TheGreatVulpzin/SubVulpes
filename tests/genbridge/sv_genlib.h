#ifndef SV_GENLIB_H
#define SV_GENLIB_H

#include "sv_game.h"

/* A test library. Its table has one function for each shape that the generator of the Lua bridge knows. */
#define SV_GENLIB_API "test.genlib"
#define SV_GENLIB_VERSION 1u
#define SV_GENLIB_LABEL 16u
#define SV_GENLIB_WEIGHTS 3u
#define SV_GENLIB_SLOTS 4u

#pragma pack(push, 8)
typedef struct {
    int32_t a;
    double b;
} SvGenPart;

typedef struct {
    uint32_t size;
    char label[SV_GENLIB_LABEL];
    int32_t level;
    uint64_t id;
    float scale;
    SvVector position;
    float weights[SV_GENLIB_WEIGHTS];
    const char *note;
    SvGenPart part;
    SvGenPart parts[2];
} SvGenItem;

typedef struct {
    uint32_t size, version;
    SvResult (SV_CALL *add)(SvOwner caller, int32_t a, int32_t b, int32_t *sum);
    SvResult (SV_CALL *move)(SvOwner caller, float factor, SvVector from, SvVector *to);
    SvResult (SV_CALL *greet)(SvOwner caller, const char *name, uint32_t *length);
    SvResult (SV_CALL *store)(SvOwner caller, uint32_t slot, const SvGenItem *item);
    SvResult (SV_CALL *load)(SvOwner caller, uint32_t slot, SvGenItem *item);
    SvResult (SV_CALL *sum_list)(SvOwner caller, const int32_t *values, uint32_t count, int64_t *total);
    SvResult (SV_CALL *sum_parts)(SvOwner caller, const SvGenPart *parts, uint32_t count, double *total);
    SvResult (SV_CALL *triple)(SvOwner caller, const int32_t values[3], int32_t *sum);
    SvResult (SV_CALL *two)(SvOwner caller, int32_t *first, double *second);
    SvResult (SV_CALL *code)(SvOwner caller);
    SvResult (SV_CALL *nothing)(SvOwner caller);
} SvGenLib;
#pragma pack(pop)

#endif
