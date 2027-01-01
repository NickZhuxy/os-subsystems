// Read the executable's high-water mark at normal exit, after the measured loop.
#include <stdio.h>
#include <stdlib.h>
__attribute__((destructor)) static void save_peak(void) {
    FILE *status = fopen("/proc/self/status", "r");
    if (!status) return;
    char line[256];
    unsigned long peak;
    while (fgets(line, sizeof line, status)) {
        if (sscanf(line, "VmHWM: %lu kB", &peak) == 1) {
            FILE *out = fopen(getenv("PEAK_FILE"), "w");
            if (out) {
                fprintf(out, "%lu\n", peak);
                fclose(out);
            }
            break;
        }
    }
    fclose(status);
}
