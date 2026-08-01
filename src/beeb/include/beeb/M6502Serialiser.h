#ifndef HEADER_5D1C7B3E48A9426FB0E2F7A16C934D8B // -*- mode:c++ -*-
#define HEADER_5D1C7B3E48A9426FB0E2F7A16C934D8B

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// Serialisation for the 6502 core.
//
// This lives in the beeb library rather than in the 6502 one, because the 6502
// library doesn't (and shouldn't) know about StateSerialiser.
//
// A saved state can be taken with the CPU part way through an instruction, so
// the state includes the tfn/ifn function pointers that say which cycle of
// which instruction is next. Those are stored by name, using the table
// M6502_ForEachFn provides, so they survive being written out by one build and
// read back by another.

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

struct M6502;
class StateSerialiser;

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// The CPU must already have been initialised with the right config - the
// config, opcode function table and interrupt function are not part of the
// saved state, since they follow from the machine type. The config's id is
// stored and checked, so loading a state into a CPU of the wrong type is an
// error rather than a mystery.
void VisitM6502(struct M6502 *cpu, StateSerialiser *s);

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

#endif
