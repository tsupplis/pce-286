/* NEC manual sections 8, 12-169 and 12-176/177: segmented 8080 round trips. */
#include <stdio.h>
#include <string.h>
#include <cpu/e8086/e8086.h>
static unsigned char ram[1<<20];
static unsigned checks,failures;
static unsigned char rd(void*p,unsigned long a){(void)p;return ram[a&0xfffff];}
static void wr(void*p,unsigned long a,unsigned char v){(void)p;ram[a&0xfffff]=v;}
static unsigned short rw(void*p,unsigned long a){return rd(p,a)|(rd(p,a+1)<<8);}
static void ww(void*p,unsigned long a,unsigned short v){wr(p,a,v);wr(p,a+1,v>>8);}
static void check(const char*s,int ok){checks++;if(!ok){failures++;printf("FAIL %s\n",s);}}
static void vector(unsigned v,unsigned cs,unsigned ip){ww(0,v*4,ip);ww(0,v*4+2,cs);}
static e8086_t* setup(unsigned model){
 e8086_t*c=e86_new();memset(ram,0,sizeof ram);
 if(model)e86_set_v30(c);else e86_set_v20(c);e86_reset(c);
 e86_set_mem(c,0,rd,wr,rw,ww);e86_set_cs(c,0);c->ip=0x100;
 e86_set_ds(c,0x2000);e86_set_ss(c,0x3000);e86_set_sp(c,0x8000);
 e86_set_bp(c,0x9000);e86_set_ax(c,0xab11);e86_set_bx(c,0x1234);
 e86_set_cx(c,0x5678);e86_set_dx(c,0x9abc);e86_set_si(c,0x1111);e86_set_di(c,0x2222);
 ram[0x100]=0x0f;ram[0x101]=0xff;ram[0x102]=0x80;
 vector(0x80,0x1000,0x100);vector(0x81,0,0x500);return c;
}
static void step(e8086_t*c,unsigned n){while(n--)e86_execute(c);}
static void roundtrip(unsigned m){
 e8086_t*c=setup(m);
 const unsigned char program[]={0x3e,0x42,0x32,0,2,0xc5,0xd1,0xed,0xed,0x81,0xed,0xfd};
 memcpy(ram+0x10100,program,sizeof program);ram[0x500]=0xfe;ram[0x501]=0xc0;ram[0x502]=0xcf;
 step(c,1);check("BRKEM vector/MD/native frame",c->ip==0x100&&e86_get_cs(c)==0x1000&&!(c->flg&0x8000)&&e86_get_sp(c)==0x7ffa&&rw(0,0x37ffa)==0x103);
 step(c,2);check("split CS fetch / DS store",e86_get_al(c)==0x42&&ram[0x20200]==0x42&&ram[0x10200]==0);
 step(c,2);check("8080 stack uses DS:BP / mapped BC DE",e86_get_dx(c)==0x5678&&e86_get_bp(c)==0x9000&&rw(0,0x28ffe)==0x5678&&e86_get_sp(c)==0x7ffa);
 step(c,1);check("CALLN native frame",c->ip==0x500&&(c->flg&0x8000)&&e86_get_sp(c)==0x7ff4&&rw(0,0x37ff4)==0x10a&&!(rw(0,0x37ff8)&0x8000));
 step(c,2);check("IRET returns emulation with native register change",c->ip==0x10a&&!(c->flg&0x8000)&&e86_get_al(c)==0x43);
 step(c,1);check("RETEM restores native frame and locks MD",c->ip==0x103&&e86_get_cs(c)==0&&(c->flg&0x8000)&&!c->nec_md_write&&e86_get_sp(c)==0x8000);
 check("unmapped registers preserved",e86_get_ah(c)==0xab&&e86_get_si(c)==0x1111&&e86_get_di(c)==0x2222&&e86_get_bx(c)==0x1234);
 e86_del(c);
}
static void events(unsigned m){
 e8086_t*c=setup(m);vector(0x20,0,0x500);ram[0x500]=0xcf;
 step(c,1);c->flg|=0x200;
 check("external interrupt accepted",!e86_interrupt(c,0x20));
 check("interrupt enters native with emulation frame",c->ip==0x500&&(c->flg&0x8000)&&!(rw(0,0x37ff8)&0x8000)&&!(c->flg&0x200));
 step(c,1);check("interrupt IRET restores emulation/IF",c->ip==0x100&&!(c->flg&0x8000)&&(c->flg&0x200));
 ram[0x10100]=0x76;c->flg&=~0x200;step(c,1);check("8080 halt retains next PC",c->ip==0x101&&(c->state&E86_STATE_HALT));
 c->irq=1;step(c,1);check("disabled INT wakes emulation without vector",!(c->state&E86_STATE_HALT)&&c->ip==0x101&&!(c->flg&0x8000));
 e86_reset(c);check("reset aborts emulation",(c->flg&0x8000)&&!c->nec_md_write&&e86_get_cs(c)==0xffff&&c->ip==0);e86_del(c);
 c=setup(m);ram[0x100]=0x9d;ww(0,0x38000,2);step(c,1);check("POPF cannot enter emulation before BRKEM",c->flg&0x8000);e86_del(c);
}
static unsigned char inta(void*p){(void)p;return 0x20;}
static unsigned char inp(void*p,unsigned long a){(void)p;return a==0x42?0x5a:0;}
static unsigned out;
static void outp(void*p,unsigned long a,unsigned char v){(void)p;if(a==0x43)out=v;}
static void workload(unsigned m){
 e8086_t*c=setup(m);unsigned i; e86_disasm_t d;
 /* 256 iterations: increment A, store successive bytes through HL, loop on B. */
 const unsigned char code[]={0x21,0,4,0x06,0,0x3e,0,0x3c,0x77,0x23,0x05,0xc2,7,1,0xed,0xfd};
 memcpy(ram+0x10100,code,sizeof code);
 e86_disasm_cur(c,&d);check("native BRKEM disassembly",!strcmp(d.op,"BRKEM")&&d.dat_n==3);
 step(c,1);e86_disasm_cur(c,&d);check("emulation instruction disassembly",!strcmp(d.op,"LXI")&&d.dat_n==3);
 for(i=0;i<2000 && !(c->flg&0x8000);i++)step(c,1);
 check("bounded 8080 guest returns",c->ip==0x103&&(c->flg&0x8000));
 for(i=0;i<256;i++)check("8080 guest buffer byte",ram[0x20400+i]==((i+1)&255));
 e86_del(c);
 c=setup(m);step(c,1);e86_set_prt(c,0,inp,outp,0,0);
 ram[0x10100]=0xdb;ram[0x10101]=0x42;ram[0x10102]=0xd3;ram[0x10103]=0x43;
 out=0;step(c,2);check("8080 IN/OUT uses machine ports",out==0x5a);e86_del(c);
 c=setup(m);step(c,1);vector(0x20,0,0x500);ram[0x500]=0xcf;
 c->inta=inta;c->irq=1;ram[0x10100]=0xfb;ram[0x10101]=0;
 step(c,1);check("NEC EI delays native IRQ",!(c->flg&0x8000));
 step(c,1);check("NEC pending IRQ enters native after next opcode",c->ip==0x500&&(c->flg&0x8000));
 step(c,1);check("IRQ resume address",c->ip==0x102&&!(c->flg&0x8000));
 ram[0x10102]=0x76;c->irq=0;step(c,1);vector(2,0,0x500);e86_trap(c,2);
 check("NMI-style vector wakes halt in native mode",!(c->state&E86_STATE_HALT)&&(c->flg&0x8000));
 step(c,1);check("NMI return resumes after HLT",c->ip==0x103&&!(c->flg&0x8000));e86_del(c);
 c=setup(m);step(c,1);vector(1,0,0x500);ram[0x500]=0xcf;c->flg|=0x100;
 step(c,1);check("8080 single-step enters native trap",c->ip==0x500&&(c->flg&0x8000)&&!(c->flg&0x100));
 step(c,1);check("single-step IRET restores mode",c->ip==0x101&&!(c->flg&0x8000));e86_del(c);
 c=setup(m);step(c,1);c->ip=0xffff;ram[0x1ffff]=0x3e;ram[0x10000]=0x67;
 step(c,1);check("code immediate wraps within CS",c->ip==1&&e86_get_al(c)==0x67);e86_del(c);
}
/* CPU INTR input with an acknowledge callback supplying vector 20h. */
static void hybrid_irq(void)
{
 static const unsigned char guest[] = {
  0xaf,       /* XOR A sets Z and parity, clears carry and N */
  0xfb,       /* EI */
  0x00,       /* NOP in the EI shadow */
  0x3c,       /* INC A must run exactly once after IRET */
  0xed, 0xfd  /* RETEM */
 };
 e8086_t *c = setup(1);
 e86_set_upd9002(c);
 memcpy(ram + 0x10100, guest, sizeof guest);
 vector(0x20, 0, 0x500);
 ram[0x500] = 0xf9; /* STC clobbers live carry in native mode */
 ram[0x501] = 0xcf; /* IRET */
 c->inta = inta;
 step(c, 1); /* BRKEM */
 e86_irq(c, 1);
 step(c, 1);
 check("hybrid IRQ masked before EI", c->ip == 0x101 && c->irq);
 step(c, 1);
 check("hybrid EI shadow", c->ip == 0x102 && c->irq);
 step(c, 1);
 check("hybrid external vector", e86_get_cs(c) == 0 && c->ip == 0x500 &&
       (c->flg & 0x8000) && !e86_get_if(c) && !c->irq);
 check("hybrid IRQ stack frame", e86_get_sp(c) == 0x7ff4 &&
       rw(0, 0x37ff4) == 0x103 && rw(0, 0x37ff6) == 0x1000 &&
       (rw(0, 0x37ff8) & 0x82ff) == 0x0244);
 step(c, 2);
 check("hybrid IRET restores mode, flags and PC", c->ip == 0x103 &&
       e86_get_cs(c) == 0x1000 && (c->flg & 0x82ff) == 0x0244 &&
       e86_get_sp(c) == 0x7ffa);
 step(c, 2);
 check("hybrid resumes and returns to caller", e86_get_al(c) == 1 &&
       e86_get_cs(c) == 0 && c->ip == 0x103 && (c->flg & 0x8000) &&
       e86_get_sp(c) == 0x8000);
 e86_del(c);
}
/* All four field forms and the byte/word variants of INM and OUTM. */
static void count_undefined(void *ext, unsigned char first, unsigned char second)
{
 (void)first;
 (void)second;
 ++*(unsigned *)ext;
}

static void native_opcode_models(void)
{
 static const unsigned char code[][4] = {
  {0x0f,0x31,0xc0}, {0x0f,0x33,0xc0}, {0x0f,0x39,0xc0,0}, {0x0f,0x3b,0xc0,0},
  {0x6c}, {0x6d}, {0x6e}, {0x6f}, {0x0f,0xfe,0x80}
 };
 unsigned model, i;
 for (model = 0; model < 3; ++model) {
  for (i = 0; i < sizeof code / sizeof code[0]; ++i) {
   unsigned rejected = 0;
   int entry = code[i][1] == 0xfe;
   int supported = entry ? model == 2 : model != 2;
   e86_disasm_t d;
   e8086_t *c = setup(model);
   if (model == 2) e86_set_upd9002(c);
   memcpy(ram + c->ip, code[i], sizeof code[i]);
   c->op_ext = &rejected;
   c->op_undef = count_undefined;
   e86_disasm_cur(c, &d);
   check("native opcode disassembly agrees with model",
         supported ? strcmp(d.op, "DB") != 0 : strcmp(d.op, "DB") == 0);
   if (entry && supported)
    check("BRKEM2 mnemonic and length", !strcmp(d.op, "BRKEM2") && d.dat_n == 3);
   step(c, 1);
   check("native opcode execution agrees with model", rejected == (unsigned)!supported);
   e86_del(c);
  }
 }
}

/* NEC-specific results reported in the VA2 R12 through R14 hardware captures. */
static void hybrid_undocumented(void)
{
 static const unsigned words[] = {0x8003, 0x8001, 0x0100, 0};
 static const unsigned flags[] = {0x84, 0x80, 4, 0x44};
 static const unsigned shifts[] = {3, 0xc0, 3, 0xc0, 2, 0xc0, 3, 0x40};
 static const unsigned shift_flags[] = {5, 0x85, 5, 0x85, 1, 0x85, 5, 1};
 unsigned char *code = ram + 0x10100;
 unsigned op, i, prefix;
 e8086_t *c = setup(1);
 e86_set_upd9002(c);
 step(c, 1);
 code[0] = 0xed;
 for (op = 0; op <= 0x77; op++) {
  if (op >= 0x40 && op != 0x74 && op != 0x75 && op != 0x77) continue;
  code[1] = op;
  for (i = 0; i < 4; i++) {
   unsigned pair;
   c->ip = 0x100;
   e86_set_cx(c, 0x55ff);
   ram[0xff] = words[i] & 255;
   ram[0] = words[i] >> 8;
   step(c, 1);
   switch ((op >> 4) & 3) {
   case 0: pair = e86_get_cx(c); break;
   case 1: pair = e86_get_dx(c); break;
   case 2: pair = e86_get_bx(c); break;
   default: pair = e86_get_bp(c); break;
   }
   check("IVT word wraps in physical page zero",
         pair == words[i] && (c->flg & 255) == flags[i] && c->ip == 0x102);
  }
 }
 for (prefix = 0; prefix < 2; prefix++) {
  unsigned addr = prefix ? 0x20500 : 0x20400;
  code[0] = prefix ? 0xfd : 0xdd;
  code[1] = 0xcb;
  code[2] = 0xff;
  for (op = 0; op < 256; op++) {
   unsigned reg = op & 7, bit = (op >> 3) & 7;
   unsigned result = 0x5a, memory = 0x81, psw = 1;
   e86_disasm_t d;
   if (reg == 6) continue;
   code[3] = op;
   c->ip = 0x100;
   c->flg = (c->flg & ~255U) | 1;
   e86_set_cx(c, 0x5a5a); e86_set_dx(c, 0x5a5a);
   e86_set_bx(c, 0x5a5a); e86_set_al(c, 0x5a);
   e86_set_si(c, 0x401); e86_set_di(c, 0x501);
   ram[addr] = memory;
   switch (op >> 6) {
   case 0: result = memory = shifts[bit]; psw = shift_flags[bit]; break;
   case 1: psw = (result & (1U << bit)) ? 1 : 0x45; break;
   case 2: result &= ~(1U << bit); break;
   case 3: result |= 1U << bit; break;
   }
   e86_disasm_cur(c, &d);
   check("indexed opcode disassembly", d.dat_n == 4 && strcmp(d.op, "DB") != 0);
   step(c, 1);
   check("indexed opcode register, memory, flags and length",
         c->nec8080.reg[reg] == result && ram[addr] == memory &&
         (c->flg & 255) == psw && c->ip == 0x104);
  }
 }
 c->nec8080.flags &= ~E8080_FLAG_UPD9002_UNDOCUMENTED;
 c->ip = 0x100;
 code[0] = 0xed; code[1] = 0;
 e86_set_cx(c, 0x55ff);
 step(c, 1);
 check("disabled IVT opcode retains original decode", e86_get_cx(c) == 0x55ff && c->ip == 0x101);
 e86_del(c);
}

static void hybrid_ed_aliases(void)
{
 unsigned op;
 unsigned char *code = ram + 0x10100;
 e8086_t *c = setup(1);
 e86_set_upd9002(c);
 step(c, 1);
 code[0] = 0xed;
 code[2] = 0xcf;
 for (op = 0x40; op <= 0xff; ++op) {
  unsigned length = 2;
  unsigned target = 0x102;
  unsigned repeat = (op >= 0xad && op <= 0xaf) || (op >= 0xb4 && op <= 0xb7);
  e86_disasm_t d;
  code[1] = op;
  c->ip = 0x100;
  c->flg = (c->flg & ~255U) | 0xd7;
  e86_set_al(c, 0xab);
  e86_set_bx(c, 0xffff);
  e86_set_dx(c, 0x400);
  e86_set_cx(c, 2);
  e86_set_bp(c, 0x400);
  ram[0x2ffff] = 0x23;
  ram[0x20000] = 0x45;
  ram[0x20001] = 0x67;
  ram[0x20002] = 0x89;
  ww(0, 0x20400, 0x5678);
  e86_disasm_cur(c, &d);
  if (op == 0x4c) {
   step(c, 1);
   target = 0x5678;
   check("ED 4C returns through the Z80 stack", e86_get_bp(c) == 0x402);
  }
  else if (op == 0x64 || op == 0x65 || op == 0x6c || op == 0x6d) {
   unsigned left = op >= 0x6c;
   step(c, 1);
   check("VA nibble rotate wraps to second byte",
         e86_get_al(c) == (left ? 0xa2 : 0xa3) && ram[0x2ffff] == (left ? 0x3b : 0xb2) &&
         ram[0x20000] == (left ? 0xb2 : 0x43) && (c->flg & 255) == (left ? 0 : 4));
  }
  else if (op == 0x7c || op == 0x7d || op == 0x7f || (op >= 0x80 && op <= 0x9f) ||
           (op >= 0xa4 && op <= 0xa7) || repeat) {
   step(c, 1);
   check("VA word transfer", rw(0,0x20400) == 0x4523 && e86_get_cx(c) == 1 &&
         e86_get_bx(c) == 1 && e86_get_dx(c) == 0x402 && (c->flg & 255) == 0xd7);
   if (repeat) {
    check("VA repeat restarts at prefix", c->ip == 0x100);
    step(c, 1);
    check("VA repeat completes", rw(0,0x20402) == 0x8967 && e86_get_cx(c) == 0 &&
          e86_get_bx(c) == 3 && e86_get_dx(c) == 0x404 && (c->flg & 255) == 0xd7);
   }
  }
  else if ((op >= 0xbc && op <= 0xec) || op >= 0xfe) {
   length = op >= 0xfe ? 2 : 3;
   target = 0x100 + length;
   step(c, 1);
   check("VA ignored opcode preserves state", e86_get_al(c) == 0xab &&
         e86_get_bx(c) == 0xffff && e86_get_cx(c) == 2 && (c->flg & 255) == 0xd7);
  }
  else continue;
  check("VA ED execution and disassembly length", c->ip == target && d.dat_n == length);
 }
 c->nec8080.flags &= ~E8080_FLAG_UPD9002_UNDOCUMENTED;
 c->ip = 0x100;
 code[1] = 0x80;
 e86_set_cx(c, 2);
 step(c, 1);
 check("disabled VA word transfer retains original decoder", e86_get_cx(c) == 2 && c->ip == 0x101);
 e86_del(c);
}

static int hybrid_probe(const char *path)
{
 unsigned steps;
 e8086_t *c = setup(1);
 FILE *f = fopen(path, "rb");
 if (!f || fread(ram + 0x7c00, 1, 512, f) != 512) {
  fprintf(stderr, "Cannot read probe %s\n", path);
  if (f) fclose(f);
  e86_del(c);
  return 1;
 }
 fclose(f);
 e86_set_upd9002(c);
 e86_reset(c);
 e86_set_cs(c, 0);
 c->ip = 0x7c00;
 for (steps = 0; steps < 128 && !(c->state & E86_STATE_HALT); steps++)
  e86_execute(c);
 hybrid_irq();
 native_opcode_models();
 hybrid_undocumented();
 hybrid_ed_aliases();
 check("upd9002 transition probe", (c->state & E86_STATE_HALT) &&
       e86_get_ax(c) == 0x9002 && e86_get_sp(c) == 0x7000);
 printf("upd9002 probe: %u steps, AX=%04x, SP=%04x\n", steps, e86_get_ax(c), e86_get_sp(c));
 e86_del(c);
 printf("upd9002: %u checks, %u failures\n", checks, failures);
 return failures != 0;
}
int main(int argc,char **argv){if(argc==2)return hybrid_probe(argv[1]);unsigned m;for(m=0;m<2;m++){roundtrip(m);events(m);workload(m);}printf("NEC 8080: %u checks, %u failures\n",checks,failures);return failures?1:0;}
