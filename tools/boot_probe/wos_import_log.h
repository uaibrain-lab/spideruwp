// SPDX-License-Identifier: MIT
// Shared by the generated import stubs and boot_probe_main.cpp.
#pragma once
struct PPCContext;
extern const char* const kWosImportNames[];
extern const unsigned kWosImportCount;
// Records the call, sets r3 = 0 and returns; aborts the probe when the
// call budget is exhausted (see boot_probe_main.cpp).
void wos_import_called(unsigned index, PPCContext& ctx, unsigned char* base);
// Implemented imports (kernel_min.cpp) note their first use with this, and
// end the probe with wos_kernel_fatal when the game takes a fatal path.
void wos_kernel_trace(const char* name);
[[noreturn]] void wos_kernel_fatal(const char* name, unsigned code, unsigned long long lr);
// kernel_objects.cpp / kernel_files.cpp hooks used by boot_probe_main.cpp.
void wos_kernel_set_base(unsigned char* base);
// XEX TLS header: template address and size, data size, dynamic slot count.
void wos_kernel_set_tls(unsigned raw_address, unsigned raw_size, unsigned data_size, unsigned slots);
// kernel_variables.cpp: fills in the addresses of the variables the game imports.
void wos_kernel_set_variables(const unsigned char* xex, decltype(sizeof 0) size, unsigned char* base);
unsigned wos_kernel_threads_started();
void wos_kernel_thread_name(const char* name);
void wos_kernel_report_waits();  // blocked guest threads (stall report)
void wos_kernel_interrupt_enter(unsigned cpu);  // graphics interrupt delivery respects IRQL
void wos_kernel_interrupt_leave(unsigned cpu);
bool wos_kernel_close_file(unsigned handle);
void wos_kernel_report_files();
void wos_kernel_debug_text(const char* text);
void wos_kernel_init_pcr(unsigned pcr, const char* role);
void wos_gpu_set_base(unsigned char* base);
void wos_gpu_report();
void wos_audio_report();
// GPU glue between kernel_gpu.cpp and pm4_runner.cpp.
void wos_pm4_kick(unsigned wptr);
void wos_pm4_report();
unsigned wos_pm4_read_reg(unsigned reg);
void wos_pm4_write_reg(unsigned reg, unsigned value);
unsigned wos_gpu_virt(unsigned gpu_address);
void wos_gpu_ring(unsigned* base_virt, unsigned* size_bytes, unsigned* rptr_writeback);
void wos_gpu_interrupt(unsigned source, unsigned cpu);
void wos_pm4_set_base(unsigned char* base);
void wos_kernel_signal_handle(unsigned handle);
void wos_kernel_queue_apc(unsigned routine, unsigned context, unsigned arg1, unsigned arg2);
// shader_dump.cpp: WOS_DUMP_SHADERS=dir writes the shader containers in guest memory.
void wos_shader_dump_start(unsigned char* base);
void wos_shader_dump_report();
