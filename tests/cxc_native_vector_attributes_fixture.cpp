using StableVector = float __attribute__((vector_size(16)));
StableVector independent_vector;
int independent_scalar;
using SelectedVector = int __attribute__((vector_size(NATIVE_BYTES)));
SelectedVector changing_vector;
