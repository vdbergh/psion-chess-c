/* The tracer of the engine's accesses (tracer.c). Written for this
 * project. */
#ifndef PSION_TRACER_H
#define PSION_TRACER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Writes the trace to $PSION_DATAMAP (with -DPSION_ACCESS_SITES; does
 * nothing without it, or without $PSION_DATAMAP). */
void psion_tracer_dump(void);

#ifdef __cplusplus
}
#endif

#endif
