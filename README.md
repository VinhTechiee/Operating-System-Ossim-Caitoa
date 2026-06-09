# Simple Operating System Simulator (OSSim - Caitoa Edition)

[![Language](https://img.shields.io/badge/Language-C-blue.svg)](https://en.wikipedia.org/wiki/C_(programming_language))
[![Platform](https://img.shields.io/badge/Platform-macOS%20%7C%20Linux-lightgrey.svg)](https://en.wikipedia.org/wiki/Unix)
[![Course](https://img.shields.io/badge/Course-CO2018%20Operating%20Systems-red.svg)](https://cse.hcmut.edu.vn/)

A C-based operating system simulator developed for the **CO2018 Operating Systems** course at the **Faculty of Computer Science and Engineering, Ho Chi Minh City University of Technology (HCMUT - VNU-HCM)**.

The project simulates core operating-system mechanisms including **multi-level queue scheduling**, **process execution**, **system calls**, **virtual memory management**, **64-bit hierarchical paging**, **page replacement**, and **kernel memory allocation**.

---

## Overview

This simulator models a simplified operating system environment where processes are loaded from configuration files, scheduled by the kernel, executed by one or more simulated CPUs, and managed through a virtual memory subsystem.

```mermaid
graph TD
    A[Input Process Files] --> B[Loader]
    B --> C[Ready Queues]
    C --> D[MLQ Scheduler]
    D --> E[Simulated CPU]
    E --> F[System Calls]
    F --> G[Kernel Services]
    G --> H[Virtual Memory Manager]
    H --> I[RAM / Swap]
```

---

## Main Features

### Multi-Level Queue Scheduling

- Supports multiple priority queues.
- Simulates process dispatching, preemption, and re-queuing.
- Supports single-CPU and multi-CPU configurations.
- Uses thread-safe synchronization for scheduler-related operations.

### Virtual Memory Management

- Simulates virtual memory areas and process address spaces.
- Supports memory allocation, deallocation, reading, and writing.
- Implements paging-based memory translation.
- Includes page fault handling and swap behavior.

### 64-bit Hierarchical Paging

The simulator includes a 64-bit paging mode that models a multi-level page-table structure:

- PGD: Page Global Directory
- P4D: Page Level 4 Directory
- PUD: Page Upper Directory
- PMD: Page Middle Directory
- PT: Page Table
- Offset within page

### Kernel Memory Allocation

- Buddy-style physical frame management.
- Slab-style object allocation for kernel-space objects.
- Kernel/user separation for safer system-call handling.

---

## Project Structure

```text
.
├── include/                 # Header files
├── src/                     # C source files
├── input/                   # OS configuration files and process traces
│   └── proc/                # Process instruction files
├── output/
│   └── final_verify/        # Verification script and expected outputs
├── docs/                    # Supporting documents and diagrams
├── Makefile                 # Build configuration
├── run.sh                   # Run all configurations
└── README.md
```

---

## Build Instructions

### Prerequisites

- GCC or Clang
- POSIX pthread library
- Python 3 for verification scripts

### Build

```bash
make clean
make all
```

After a successful build, the executable file `os` will be generated in the project root.

---

## Run the Simulator

Run the simulator with one configuration file from the `input/` directory:

```bash
./os <config_name>
```

Example:

```bash
./os sched_0
```

Another example:

```bash
./os os_1_mlq_paging
```

---

## Run All Test Configurations

```bash
chmod +x run.sh
./run.sh
```

Generated outputs will be saved to:

```text
output/*.output
```

---

## Verification Suite

Build the project first:

```bash
make clean
make all
```

Then run:

```bash
python3 output/final_verify/run_verify.py
```

The script compares actual outputs against expected reference files in:

```text
output/final_verify/result_memory/
output/final_verify/result_sched/
```

Generated verification logs are saved in:

```text
output/final_verify/actual/
output/final_verify/diff/
```

---

## Notes

- The `Makefile` uses `-iquote include` instead of `-Iinclude` to avoid conflicts between the project header `include/sched.h` and the Linux system header `<sched.h>`.
- Some multi-CPU outputs may vary in ordering across machines because the simulator uses threads. If exact verification differs, inspect the generated diff files under `output/final_verify/diff/`.
- Build artifacts, generated outputs, and verification logs are ignored by `.gitignore`.
- If this repository is made public, remove any course-provided assignment PDFs or materials that should not be redistributed.
