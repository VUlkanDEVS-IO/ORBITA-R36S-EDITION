#define _POSIX_C_SOURCE 200809L
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
/* Safe launcher for user-supplied native AArch64 ELF payloads.
   This does not emulate Xbox/PS2 instruction sets or bypass DRM. */
int main(int argc,char **argv){
 if(argc<2){fprintf(stderr,"Uso: orbita-exec /caminho/do/executavel [argumentos...]\n");return 64;}
 int fd=open(argv[1],O_RDONLY|O_CLOEXEC);if(fd<0){perror("open");return 66;}
 unsigned char h[sizeof(Elf64_Ehdr)];ssize_t n=read(fd,h,sizeof h);close(fd);
 if(n!=(ssize_t)sizeof h||memcmp(h,ELFMAG,SELFMAG)||h[EI_CLASS]!=ELFCLASS64||h[EI_DATA]!=ELFDATA2LSB||h[EI_VERSION]!=EV_CURRENT){fprintf(stderr,"ORBITA EXEC: arquivo nao e um ELF64 valido.\n");return 65;}
 Elf64_Ehdr *eh=(Elf64_Ehdr*)h;if(eh->e_machine!=EM_AARCH64){fprintf(stderr,"ORBITA EXEC: arquitetura incompatível (esperado AArch64, e_machine=%u).\n",eh->e_machine);return 65;}
 execv(argv[1],&argv[1]);fprintf(stderr,"execv: %s\n",strerror(errno));return 70;
}
