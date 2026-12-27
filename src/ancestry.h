/*
 * Advisory process ancestry check for opt-in terminal swallowing (A1f).
 * See LICENSE file for copyright and license details.
 *
 * Traverses Linux /proc/<pid>/stat parent links up to 64 hops.
 * Returns 1 if child strictly descends from ancestor, 0 otherwise
 * (including equal/invalid PIDs, read/parse failures, and non-Linux).
 */
#ifndef DWL_ANCESTRY_H
#define DWL_ANCESTRY_H

#include <sys/types.h>

int process_descends_from(pid_t child, pid_t ancestor);

#endif /* DWL_ANCESTRY_H */
