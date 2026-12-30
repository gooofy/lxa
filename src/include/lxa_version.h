/*
 * lxa version information
 * 
 * This is the only place with lxa's version number: CMakeLists.txt, the shell,
 * `lxa --version` and tools/release.sh take it from here (doc/releasing.md).
 * 
 * Version number format: MAJOR.MINOR.PATCH
 * - MAJOR: Incompatible API changes, major milestones
 * - MINOR: New features, backward-compatible changes  
 * - PATCH: Bug fixes, minor improvements
 */

#ifndef LXA_VERSION_H
#define LXA_VERSION_H

#define LXA_VERSION_STRING  "0.16.1"

/* Build date - automatically set by compiler */
#define LXA_BUILD_DATE      __DATE__
#define LXA_BUILD_TIME      __TIME__

#endif /* LXA_VERSION_H */
