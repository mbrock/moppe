// FTLC exports main and generates C ABI thunks for callbacks passed to C.
// Keep these pointers in the same private shared object as the live loader.
typedef float (*Evaluate) (int, int);
typedef int (*Swap) (unsigned long);
static Evaluate evaluate;
static Swap swap;

void moppe_install (Evaluate step, Swap commit) {
  evaluate = step;
  swap = commit;
}

extern int main (void);
void moppe_bind (Evaluate* step, Swap* commit) {
  main ();
  *step = evaluate;
  *commit = swap;
}
