// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on the game thread that spins at the boot gate, through ptrace.
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <machine/reg.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "inject.h"
#include "settings.h"

#define PAGE 0x4000UL
#define EBOOT 0x400000L
// eboot.bin (1.29) `call *%rax; ret`: libkernel's _thr_alloc_specific wants a caller inside a registered module.
#define CALL_RAX_RET (EBOOT + 0x8B5BD)

extern const uint8_t plugin_start[], plugin_end[];
__asm__(".section .rodata\n.balign 16\n.global plugin_start\nplugin_start:\n.incbin \"" PLUGIN_PATH "\"\n"
        ".global plugin_end\nplugin_end:\n.previous\n");

static const uint8_t *g_elf; // the plugin to load: choose_plugin
static pid_t g_pid;
static lwpid_t g_tid;
static struct reg g_orig;
static intptr_t g_trap;

static int pt(int request, pid_t pid, void *addr, int data) {
    return (int)syscall(SYS_ptrace, request, pid, addr, data);
}

static int peek(intptr_t addr, void *buf, size_t len) {
    take_rights();
    return mdbg_copyout(g_pid, addr, buf, len);
}

static int poke(intptr_t addr, const void *buf, size_t len) {
    for (size_t done = 0; done < len; done += PAGE) {
        const size_t n = len - done < PAGE ? len - done : PAGE;
        if (write_code(g_pid, addr + done, (const uint8_t *)buf + done, n))
            return -1;
    }
    return 0;
}

static int wait_stop(int *status, int ms) {
    for (int i = 0; i < ms; i++) {
        if (waitpid(g_pid, status, WNOHANG) == g_pid)
            return 1;
        usleep(1000);
    }
    return 0;
}

static void detach(void) {
    take_rights();
    for (int i = 0; i < 100; i++) {
        if (!pt(PT_DETACH, g_pid, (void *)1, 0) || (errno == ESRCH && kill(g_pid, 0)))
            break;
        kill(g_pid, SIGSTOP);
        usleep(5000);
        waitpid(g_pid, NULL, WNOHANG);
    }
    kill(g_pid, SIGCONT);
}

// Attaches until a thread is found spinning at the gate, which leaves the game stopped and that thread ours.
static int catch_gate(intptr_t gate) {
    static lwpid_t lwps[512];
    for (int attempt = 0; attempt < 120; attempt++) {
        take_rights();
        int status = 0;
        if (pt(PT_ATTACH, g_pid, NULL, 0)) {
            say("attach: errno %d\n", errno);
        } else if (!wait_stop(&status, 5000)) {
            say("attach: the game did not stop\n");
            detach();
        } else {
            const int n = pt(PT_GETLWPLIST, g_pid, lwps, 512);
            for (int i = 0; i < n; i++) {
                if (!pt(PT_GETREGS, lwps[i], &g_orig, 0) && g_orig.r_rip == gate) {
                    g_tid = lwps[i];
                    say("game thread %d is at the gate (%d threads, attempt %d)\n", (int)g_tid, n, attempt);
                    return 0;
                }
            }
            detach();
        }
        if (kill(g_pid, 0))
            return -1;
        usleep(500000);
    }
    return -1;
}

// Runs fn(a..f) on the parked thread and waits for it to return into an int3. Returns 0 on success.
static int call(intptr_t fn, uint64_t *ret, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f,
                int timeout_ms) {
    struct reg r = g_orig;
    r.r_rip = fn;
    r.r_rsp = ((g_orig.r_rsp - 4096) & ~15L) - 8;
    r.r_rdi = a, r.r_rsi = b, r.r_rdx = c, r.r_rcx = d, r.r_r8 = e, r.r_r9 = f, r.r_rax = 0;
    if (poke(r.r_rsp, &g_trap, sizeof(g_trap))) {
        say("call %lx: cannot write the stack\n", fn);
        return -1;
    }
    take_rights();
    if (pt(PT_SETREGS, g_tid, &r, 0) || pt(PT_CONTINUE, g_pid, (void *)1, 0)) {
        say("call %lx: errno %d\n", fn, errno);
        return -1;
    }
    for (int ms = 0; ms < timeout_ms; ms++) {
        int status = 0;
        if (waitpid(g_pid, &status, WNOHANG) != g_pid) {
            usleep(1000);
            continue;
        }
        if (!WIFSTOPPED(status)) {
            say("call %lx: the game exited (status %x)\n", fn, status);
            return -1;
        }
        const int sig = WSTOPSIG(status);
        struct ptrace_lwpinfo lwp;
        memset(&lwp, 0, sizeof(lwp));
        take_rights();
        pt(PT_LWPINFO, g_pid, &lwp, sizeof(lwp));
        if (lwp.pl_lwpid == g_tid && (sig == SIGTRAP || sig == SIGSEGV || sig == SIGBUS || sig == SIGILL)) {
            struct reg end;
            pt(PT_GETREGS, g_tid, &end, 0);
            if (sig == SIGTRAP && end.r_rip == g_trap + 1) {
                if (ret)
                    *ret = end.r_rax;
                return 0;
            }
            say("call %lx: signal %d at rip %lx, rsp %lx\n", fn, sig, end.r_rip, end.r_rsp);
            return -1;
        }
        pt(PT_CONTINUE, g_pid, (void *)1, sig == SIGSTOP ? 0 : sig);
    }
    say("call %lx: no return in %d ms\n", fn, timeout_ms);
    kill(g_pid, SIGSTOP);
    wait_stop(&(int){0}, 2000);
    return -1;
}

static intptr_t lib_sym(const char *lib, const char *name) {
    uint32_t handle = 0;
    take_rights();
    if (kernel_dynlib_handle(g_pid, lib, &handle))
        return 0;
    const intptr_t a = kernel_dynlib_dlsym(g_pid, handle, name);
    return a > 0 ? a : 0;
}

// The image goes through a file that the game thread reads itself: writing it from outside with mdbg hung at the
// first 2 MiB boundary of the mapping (twice at 0x200200000).
#define IMAGE_PATH "/data/ProsperoSkate/launcher.img"

static int load_image(intptr_t base, const uint8_t *img, size_t len, intptr_t scratch) {
    const int fd = open(IMAGE_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        say("cannot create %s\n", IMAGE_PATH);
        return -1;
    }
    size_t done = 0;
    while (done < len) {
        const ssize_t n = write(fd, img + done, len - done);
        if (n <= 0)
            break;
        done += n;
    }
    close(fd);
    const intptr_t open_fn = lib_sym("libkernel.sprx", "sceKernelOpen");
    const intptr_t read_fn = lib_sym("libkernel.sprx", "sceKernelRead");
    const intptr_t close_fn = lib_sym("libkernel.sprx", "sceKernelClose");
    uint64_t ret = 0;
    if (done != len || !open_fn || !read_fn || !close_fn || poke(scratch, IMAGE_PATH, sizeof(IMAGE_PATH)) ||
        call(open_fn, &ret, scratch, 0, 0, 0, 0, 0, 10000) || (int32_t)ret < 0) {
        say("cannot open the image in the game: %x\n", (unsigned)ret);
        return -1;
    }
    const uint64_t in_game = (uint32_t)ret;
    for (done = 0; done < len; done += (uint32_t)ret) {
        const size_t n = len - done < 0x100000 ? len - done : 0x100000;
        if (call(read_fn, &ret, in_game, base + done, n, 0, 0, 0, 30000) || (int32_t)ret <= 0) {
            say("read failed at %zx: %x\n", done, (unsigned)ret);
            return -1;
        }
        progress(20 + (int)(done * 60 / len));
    }
    call(close_fn, &ret, in_game, 0, 0, 0, 0, 0, 10000);
    unlink(IMAGE_PATH);
    say("read %zx bytes into the game\n", done);
    return 0;
}

// ---- the embedded plugin ----

static const Elf64_Phdr *g_ph;
static int g_nph;

static const void *at_vaddr(uint64_t va) {
    for (int i = 0; i < g_nph; i++)
        if (g_ph[i].p_type == PT_LOAD && va >= g_ph[i].p_vaddr && va < g_ph[i].p_vaddr + g_ph[i].p_filesz)
            return g_elf + g_ph[i].p_offset + (va - g_ph[i].p_vaddr);
    return NULL;
}

static uint64_t export_of(const char *want) {
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)g_elf;
    const Elf64_Shdr *sh = (const Elf64_Shdr *)(g_elf + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB && sh[i].sh_type != SHT_DYNSYM)
            continue;
        const Elf64_Sym *s = (const Elf64_Sym *)(g_elf + sh[i].sh_offset);
        const char *str = (const char *)(g_elf + sh[sh[i].sh_link].sh_offset);
        for (size_t k = 0; k < sh[i].sh_size / sizeof(*s); k++)
            if (s[k].st_shndx != SHN_UNDEF && !strcmp(str + s[k].st_name, want))
                return s[k].st_value;
    }
    return 0;
}

#define MAX_LIBS 32
#define MAX_LATE 16

// For testing: with plugin_file=1 in config.ini, a plugin sent as TEST_FILE is loaded instead of the one inside this program.
// Replacing the running launcher is what the console went down in on 2026-12-31; a new plugin then needs no new launcher.
#define TEST_FILE "/data/ProsperoSkate/plugin-test.elf"

static void choose_plugin(void) {
    static uint8_t *test;
    g_elf = plugin_start;
    free(test);
    test = NULL;
    const int fd = setting("plugin_file", 0) ? open(TEST_FILE, O_RDONLY) : -1;
    if (fd < 0)
        return;
    const off_t size = lseek(fd, 0, SEEK_END);
    size_t done = 0;
    if (size > (off_t)sizeof(Elf64_Ehdr) && size < 64 << 20 && lseek(fd, 0, SEEK_SET) == 0 && (test = malloc((size_t)size)))
        for (ssize_t n; done < (size_t)size && (n = read(fd, test + done, (size_t)size - done)) > 0;)
            done += (size_t)n;
    close(fd);
    // A file still being sent has no section headers at its end yet.
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)test;
    if (test && done == (size_t)size && !memcmp(test, "\x7f" "ELF", 4) && eh->e_shoff + (uint64_t)eh->e_shnum * sizeof(Elf64_Shdr) <= done) {
        g_elf = test;
        say("using %s (%zu bytes)\n", TEST_FILE, done);
    } else
        say("%s is not whole, the plugin inside is used\n", TEST_FILE);
}

static int load_and_start(void) {
    choose_plugin();
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)g_elf;
    g_ph = (const Elf64_Phdr *)(g_elf + eh->e_phoff);
    g_nph = eh->e_phnum;
    const Elf64_Dyn *dyn = NULL;
    uint64_t span = 0, file_span = 0;
    for (int i = 0; i < g_nph; i++) {
        if (g_ph[i].p_type == PT_DYNAMIC)
            dyn = (const Elf64_Dyn *)(g_elf + g_ph[i].p_offset);
        if (g_ph[i].p_type != PT_LOAD)
            continue;
        if (g_ph[i].p_vaddr + g_ph[i].p_memsz > span)
            span = g_ph[i].p_vaddr + g_ph[i].p_memsz;
        if (g_ph[i].p_vaddr + g_ph[i].p_filesz > file_span)
            file_span = g_ph[i].p_vaddr + g_ph[i].p_filesz;
    }
    span = (span + PAGE - 1) & ~(PAGE - 1);

    const Elf64_Sym *symtab = NULL;
    const char *strtab = NULL;
    const Elf64_Rela *rela[2] = {NULL, NULL};
    size_t rela_size[2] = {0, 0};
    uint64_t needed[MAX_LIBS];
    int nlibs = 0;
    for (; dyn && dyn->d_tag != DT_NULL; dyn++) {
        switch (dyn->d_tag) {
        case DT_NEEDED: if (nlibs < MAX_LIBS) needed[nlibs++] = dyn->d_un.d_val; break;
        case DT_SYMTAB: symtab = at_vaddr(dyn->d_un.d_ptr); break;
        case DT_STRTAB: strtab = at_vaddr(dyn->d_un.d_ptr); break;
        case DT_RELA: rela[0] = at_vaddr(dyn->d_un.d_ptr); break;
        case DT_RELASZ: rela_size[0] = dyn->d_un.d_val; break;
        case DT_JMPREL: rela[1] = at_vaddr(dyn->d_un.d_ptr); break;
        case DT_PLTRELSZ: rela_size[1] = dyn->d_un.d_val; break;
        }
    }
    const uint64_t load_off = export_of("plugin_load");
    if (!symtab || !strtab || !load_off) {
        say("the embedded plugin is not what is expected\n");
        return -1;
    }
    static char libs[MAX_LIBS][64];
    for (int i = 0; i < nlibs; i++) {
        snprintf(libs[i], sizeof(libs[i]), "%s", strtab + needed[i]);
        char *dot = strstr(libs[i], ".so");
        if (dot)
            strcpy(dot, ".sprx");
    }

    const intptr_t mmap_fn = lib_sym("libkernel.sprx", "mmap");
    const intptr_t mprotect_fn = lib_sym("libkernel.sprx", "sceKernelMprotect");
    const intptr_t sysmodule = lib_sym("libSceSysmodule.sprx", "sceSysmoduleLoadModule");
    if (!mmap_fn || !mprotect_fn) {
        say("libkernel is not resolved\n");
        return -1;
    }
    uint64_t ret = 0;
    static const struct { const char *lib; int id; } mods[] = {{"libSceSsl.sprx", 0xB}, {"libSceImeDialog.sprx", 0x96}};
    for (size_t i = 0; i < 2 && sysmodule; i++) {
        if (call(sysmodule, &ret, mods[i].id, 0, 0, 0, 0, 0, 10000))
            return -1;
        say("sysmodule %s: %x\n", mods[i].lib, (unsigned)ret);
    }

    progress(10);
    // One page of our own for the stubs: the pthread_setspecific trampolines and "return -1".
    uint64_t stubs = 0, base = 0;
    if (call(mmap_fn, &stubs, 0, PAGE, PROT_READ | PROT_WRITE, 0x1002, ~0UL, 0, 10000) || (int64_t)stubs <= 0 ||
        call(mmap_fn, &base, 0, span, PROT_READ | PROT_WRITE, 0x1002, ~0UL, 0, 10000) || (int64_t)base <= 0) {
        say("mmap failed\n");
        return -1;
    }
    say("mapped %lx bytes at %lx\n", span, base);

    uint8_t stub[PAGE];
    memset(stub, 0xCC, sizeof(stub));
    size_t stub_used = 0;
    static const uint8_t minus_one[] = {0xb8, 0xff, 0xff, 0xff, 0xff, 0xc3};
    memcpy(stub, minus_one, sizeof(minus_one));
    stub_used = 16;

    uint8_t *img = calloc(1, file_span);
    if (!img)
        return -1;
    for (int i = 0; i < g_nph; i++)
        if (g_ph[i].p_type == PT_LOAD)
            memcpy(img + g_ph[i].p_vaddr, g_elf + g_ph[i].p_offset, g_ph[i].p_filesz);

    struct { const char *name; uint64_t slot; } late[MAX_LATE];
    int nlate = 0, unresolved = 0, count = 0;
    static uint64_t cache[4096];
    memset(cache, 0, sizeof(cache)); // addresses of this launch only: the launcher stays resident
    for (int t = 0; t < 2; t++) {
        for (size_t k = 0; k < rela_size[t] / sizeof(Elf64_Rela); k++) {
            const Elf64_Rela *r = &rela[t][k];
            const uint32_t type = ELF64_R_TYPE(r->r_info), si = ELF64_R_SYM(r->r_info);
            uint64_t val;
            if (type == R_X86_64_RELATIVE) {
                val = base + r->r_addend;
            } else if (type == R_X86_64_GLOB_DAT || type == R_X86_64_JMP_SLOT || type == R_X86_64_64) {
                const Elf64_Sym *s = &symtab[si];
                const char *name = strtab + s->st_name;
                if (s->st_shndx != SHN_UNDEF) {
                    val = base + s->st_value;
                } else if (si < 4096 && cache[si]) {
                    val = cache[si];
                } else {
                    val = 0;
                    for (int i = 0; i < nlibs && !val; i++)
                        val = lib_sym(libs[i], name);
                    if (!val && !strncmp(name, "sceImeDialog", 12) && nlate < MAX_LATE) {
                        late[nlate].name = name;
                        late[nlate++].slot = base + r->r_offset;
                        val = stubs;
                    } else if (!val) {
                        say("unresolved: %s\n", name);
                        unresolved++;
                    } else if (!strcmp(name, "pthread_setspecific") || !strcmp(name, "scePthreadSetspecific")) {
                        uint8_t *p = stub + stub_used;
                        const uint64_t target = val, gadget = CALL_RAX_RET;
                        p[0] = 0x48, p[1] = 0xb8, memcpy(p + 2, &target, 8);  // movabs target, %rax
                        p[10] = 0x49, p[11] = 0xbb, memcpy(p + 12, &gadget, 8); // movabs gadget, %r11
                        p[20] = 0x41, p[21] = 0xff, p[22] = 0xd3, p[23] = 0xc3; // call *%r11; ret
                        val = stubs + stub_used;
                        stub_used += 32;
                    }
                    if (val && si < 4096)
                        cache[si] = val;
                    count++;
                }
                if (type == R_X86_64_64)
                    val += r->r_addend;
            } else {
                say("unsupported relocation %u\n", type);
                free(img);
                return -1;
            }
            memcpy(img + r->r_offset, &val, sizeof(val));
        }
    }
    say("resolved %d symbols, %d late, %d unresolved\n", count - unresolved - nlate, nlate, unresolved);
    uint8_t gadget[3] = {0};
    if (unresolved || peek(CALL_RAX_RET, gadget, 3) || memcmp(gadget, "\xff\xd0\xc3", 3)) {
        say("not loading: unresolved symbols or unexpected bytes at the gadget\n");
        free(img);
        return -1;
    }

    progress(20);
    const int wrote = load_image(base, img, file_span, stubs) || poke(stubs, stub, sizeof(stub));
    free(img);
    if (wrote) {
        say("could not write the plugin\n");
        return -1;
    }
    if (call(mprotect_fn, &ret, stubs, PAGE, 7, 0, 0, 0, 10000) || (uint32_t)ret)
        return -1;
    for (int i = 0; i < g_nph; i++) {
        if (g_ph[i].p_type != PT_LOAD || !(g_ph[i].p_flags & PF_X))
            continue;
        const uint64_t a = (base + g_ph[i].p_vaddr) & ~(PAGE - 1);
        const uint64_t b = (base + g_ph[i].p_vaddr + g_ph[i].p_memsz + PAGE - 1) & ~(PAGE - 1);
        if (call(mprotect_fn, &ret, a, b - a, 7, 0, 0, 0, 10000) || (uint32_t)ret) {
            say("mprotect failed: %x\n", (unsigned)ret);
            return -1;
        }
    }

    progress(90);
    say("calling plugin_load at %lx\n", base + load_off);
    if (call(base + load_off, &ret, 0, 0, 0, 0, 0, 0, 60000))
        return -1;
    say("plugin_load returned %x\n", (unsigned)ret);
    for (int i = 0; i < nlate; i++)
        say("late symbol left as a stub: %s\n", late[i].name);
    return (uint32_t)ret ? -1 : 0;
}

int inject_plugin(pid_t pid, intptr_t gate, const uint8_t *gate_bytes, size_t gate_len) {
    g_pid = pid;
    // Calls return into an int3 placed just past the gate: that function only runs once, and it is being held.
    g_trap = gate + 8;
    static const uint8_t int3 = 0xCC;
    uint8_t under_trap = 0;
    if (peek(g_trap, &under_trap, 1) || write_code(pid, g_trap, &int3, 1)) {
        say("could not place the return trap\n");
        write_code(pid, gate, gate_bytes, gate_len);
        return -1;
    }
    if (catch_gate(gate)) {
        say("the game thread was not caught at the gate\n");
        write_code(pid, g_trap, &under_trap, 1);
        write_code(pid, gate, gate_bytes, gate_len);
        return -1;
    }
    static struct fpreg fp;
    take_rights();
    const int have_fp = !pt(PT_GETFPREGS, g_tid, &fp, 0);
    const int rc = load_and_start();
    const int back = write_code(pid, g_trap, &under_trap, 1) | write_code(pid, gate, gate_bytes, gate_len);
    take_rights();
    pt(PT_SETREGS, g_tid, &g_orig, 0);
    if (have_fp)
        pt(PT_SETFPREGS, g_tid, &fp, 0);
    detach();
    say("gate restored (%d), detached\n", back);
    return rc || back ? -1 : 0;
}
