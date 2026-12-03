#include <pebble.h>

int main(void) {
  Window *w = window_create();
  window_stack_push(w, true);

#ifdef PBL_DEBUG
  // Built with `pebble build --debug`: enable the xsbug JavaScript debugger.
  ModdableCreationRecord cr = {
    .recordSize = sizeof(cr),
    .stack = 8192,
    .slot = 36864, // SDK 4.44 base runtime + watchface launch needs >28 KB slots.
    .chunk = 22528, // Runs at ~17.7 KB; all three pools must be explicit.
    .flags = kModdableCreationFlagDebug,
  };
  moddable_createMachine(&cr);
#else
  ModdableCreationRecord cr = {
    .recordSize = sizeof(cr),
    .stack = 8192,
    .slot = 36864, // SDK 4.44 base runtime + watchface launch needs >28 KB slots.
    .chunk = 22528, // Runs at ~17.7 KB; all three pools must be explicit.
    .flags = 0,
  };
  moddable_createMachine(&cr);
#endif

  window_destroy(w);
}
