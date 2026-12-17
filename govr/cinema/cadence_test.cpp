#include "cadence.h"
static_assert(refreshHz(23976) == 72 && refreshHz(24000) == 72);
static_assert(refreshHz(29970) == 60 && refreshHz(30000) == 60);
static_assert(refreshHz(25000) == 72 && refreshHz(36000) == 72);
static_assert(refreshHz(59940) == 60 && refreshHz(60000) == 60);
static_assert(refreshHz(0) == 60 && refreshHz(-1) == 60);
static_assert(refreshHz(12000) == 60 && refreshHz(72000) == 72);
int main() {}
