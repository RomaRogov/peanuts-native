// Linux port: the companion runtime (dm/peanuts/rt, Eden Duo's DSMod runtime in C++) is for the second screen of a dual-screen handheld, which a Linux handheld
// does not have. These stand in for its C interface: no runtime is made (pn_rt_create answers NULL, which dm/peanuts/peanuts.c takes as "no companion"),
// and the pad gate passes every input through.
#include "../dm/peanuts/rt/peanuts_rt.h"
#include <string.h>
PnRt *pn_rt_create(const PnRtConfig *config) { (void)config; return NULL; }
void pn_rt_destroy(PnRt *rt) { (void)rt; }
void pn_rt_tick(PnRt *rt) { (void)rt; }
void pn_rt_set_panel(PnRt *rt, uint32_t w, uint32_t h) { (void)rt; (void)w; (void)h; }
void pn_rt_set_companions_disabled(int disabled) { (void)disabled; }
void pn_rt_set_present(PnRt *rt, int shown) { (void)rt; (void)shown; }
void pn_rt_lifecycle(PnRt *rt, int suspended) { (void)rt; (void)suspended; }
void pn_rt_pad_state(PnRt *rt, uint32_t npad_id, uint64_t buttons, const int32_t axes[4]) { (void)rt; (void)npad_id; (void)buttons; (void)axes; }
int pn_rt_pad_gate(int slot, uint64_t *buttons, int32_t axes[4]) { (void)slot; (void)buttons; (void)axes; return 0; }
void pn_rt_stop_stats(uint64_t *stops, uint64_t *failed, uint64_t *longest_us) { if (stops) *stops = 0; if (failed) *failed = 0; if (longest_us) *longest_us = 0; }
int pn_rt_frame(PnRt *rt, uint32_t *w, uint32_t *h, uint32_t *out_rgba, size_t out_capacity) { (void)rt; (void)out_rgba; (void)out_capacity; if (w) *w = 0; if (h) *h = 0; return 0; }
void pn_rt_touch(PnRt *rt, uint32_t finger_id, uint32_t x, uint32_t y, int down) { (void)rt; (void)finger_id; (void)x; (void)y; (void)down; }
int pn_rt_set_page(PnRt *rt, const char *page_id) { (void)rt; (void)page_id; return 0; }
size_t pn_rt_status(PnRt *rt, char *buf, size_t n) { (void)rt; if (n) buf[0] = 0; return 0; }
