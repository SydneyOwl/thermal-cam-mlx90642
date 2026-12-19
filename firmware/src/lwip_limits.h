#pragma once
// A 65535-byte window can hold about 46 segments at the measured 1440-byte MSS.
#define TCP_OOSEQ_PBUFS_LIMIT(pcb) 46
