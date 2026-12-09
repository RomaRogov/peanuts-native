// Linux port: getauxval without glibc's <elf.h>, whose Elf64_* typedefs clash with the host's own (dm/host/dm.h); Bionic's <sys/auxv.h> does not include <elf.h>
#pragma once
#define AT_HWCAP 16
#define AT_HWCAP2 26
#ifndef HWCAP_AES
#define HWCAP_AES (1ul << 3)
#define HWCAP_SHA2 (1ul << 6)
#define HWCAP_PACA (1ul << 30)
#endif
unsigned long getauxval(unsigned long type);
