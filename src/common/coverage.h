/*
 * coverage.h - which decompiled code a test run really executed.
 *
 * Decompiled functions mark themselves, and the branches worth knowing
 * about, with OO_COVER("name"). Builds that define OO_COVERAGE (the hybrid
 * and the unit tests that compare with the original) count the marks, so a
 * corpus run shows what it exercised: the hybrid counts calls from original
 * code at each patch, but calls from C to C only through these marks. In
 * every other build OO_COVER() compiles to nothing.
 */
#ifndef OO_COMMON_COVERAGE_H
#define OO_COMMON_COVERAGE_H

#ifdef OO_COVERAGE
#ifdef __cplusplus
extern "C" {
#endif
/* Provided by the build that defines OO_COVERAGE. `name` is a string literal. */
void oo_coverage_hit(const char *name);
#ifdef __cplusplus
}
#endif
#define OO_COVER(name) oo_coverage_hit(name)
#else
#define OO_COVER(name) ((void)0)
#endif

#endif /* OO_COMMON_COVERAGE_H */
