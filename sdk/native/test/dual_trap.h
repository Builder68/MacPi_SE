/* dual_trap.h - for dual_test.sh: the ARM half's __builtin_trap() becomes this call into the host harness */
void a68d_test_trap(void) __attribute__((noreturn));
