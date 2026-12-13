#define _POSIX_C_SOURCE 200809L
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* DARKexec: native Linux ELF64/AArch64 launcher.
   It is not an Xbox/PS2 emulator and does not convert XEX/ISO files. */
static int reject(const char *message, int code) {
    fprintf(stderr, "DARKexec: %s\n", message);
    return code;
}
int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Uso: DARKexec <ELF-AArch64> [argumentos...]\n");
        return 64;
    }
    int fd = open(argv[1], O_RDONLY | O_CLOEXEC);
    if (fd < 0) { perror("DARKexec: open"); return 66; }

    struct stat st;
    if (fstat(fd, &st) != 0) {
        perror("DARKexec: fstat"); close(fd); return 66;
    }
    if (!S_ISREG(st.st_mode) || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd); return reject("arquivo ELF ausente, curto ou nao regular.", 65);
    }

    Elf64_Ehdr eh;
    ssize_t got = pread(fd, &eh, sizeof(eh), 0);
    close(fd);
    if (got != (ssize_t)sizeof(eh) ||
        memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 ||
        eh.e_ident[EI_CLASS] != ELFCLASS64 ||
        eh.e_ident[EI_DATA] != ELFDATA2LSB ||
        eh.e_ident[EI_VERSION] != EV_CURRENT ||
        eh.e_version != EV_CURRENT) {
        return reject("cabecalho ELF64 little-endian invalido.", 65);
    }
    if (eh.e_machine != EM_AARCH64)
        return reject("arquitetura incorreta: esperado ELF AArch64.", 65);
    if (eh.e_type != ET_EXEC && eh.e_type != ET_DYN)
        return reject("tipo ELF nao executavel (esperado ET_EXEC ou ET_DYN).", 65);
    if (eh.e_ehsize != sizeof(Elf64_Ehdr))
        return reject("tamanho de cabecalho ELF inesperado.", 65);
    if (eh.e_phnum && (eh.e_phentsize != sizeof(Elf64_Phdr) ||
        eh.e_phoff > (uint64_t)st.st_size ||
        (uint64_t)eh.e_phnum * sizeof(Elf64_Phdr) >
        (uint64_t)st.st_size - eh.e_phoff))
        return reject("tabela de segmentos ELF fora dos limites do arquivo.", 65);

    execv(argv[1], &argv[1]);
    fprintf(stderr, "DARKexec: execv: %s\n", strerror(errno));
    return errno == ENOEXEC ? 65 : 70;
}