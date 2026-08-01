#include <shared/system.h>
#include <shared/debug.h>
#include <beeb/M6502Serialiser.h>
#include <beeb/StateSerialiser.h>
#include <6502/6502.h>
#include <map>
#include <string>
#include <vector>
#include <string.h>

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

// Name used for a null function pointer. The 6502 core never uses a name
// starting with a space, so this can't collide with a real one.
static const char NULL_FN_NAME[] = " null";

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

namespace {

struct FnNames {
    std::map<std::string, M6502Fn> fn_by_name;
    std::map<M6502Fn, std::string> name_by_fn;
};

} // namespace

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void AddFnName(const char *name, M6502Fn fn, void *context) {
    auto names = (FnNames *)context;

    names->fn_by_name[name] = fn;

    // The same function can appear under more than one name - the first one
    // wins, so that saving is deterministic.
    names->name_by_fn.emplace(fn, name);
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static const FnNames &GetFnNames() {
    static const FnNames *s_names = []() {
        auto names = new FnNames;
        M6502_ForEachFn(&AddFnName, names);
        return names;
    }();

    return *s_names;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

static void VisitFn(M6502Fn *fn, StateSerialiser *s) {
    const FnNames &names = GetFnNames();

    std::string name;

    if (s->IsSaving()) {
        if (!*fn) {
            name = NULL_FN_NAME;
        } else {
            auto it = names.name_by_fn.find(*fn);
            if (it == names.name_by_fn.end()) {
                // Every function the CPU can stop on ought to be in the table.
                // If this fires, the state can't be saved faithfully, and
                // saving something wrong would be worse than failing.
                s->SetError("unknown 6502 function - state can't be saved");
                return;
            }

            name = it->second;
        }
    }

    s->String(&name);

    if (s->IsLoading()) {
        if (name == NULL_FN_NAME) {
            *fn = nullptr;
            return;
        }

        auto it = names.fn_by_name.find(name);
        if (it == names.fn_by_name.end()) {
            s->SetError("saved state refers to unknown 6502 function '" + name + "'");
            return;
        }

        *fn = it->second;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

void VisitM6502(struct M6502 *cpu, StateSerialiser *s) {
    StateSerialiserChunk chunk(s, "6502", 1);

    // The config isn't part of the state - it follows from the machine type,
    // and the CPU has already been initialised with it. Check it matches, so
    // that a state saved from a Master doesn't quietly load into a Model B's
    // CPU.
    char id[8] = {};
    if (s->IsSaving()) {
        ASSERT(cpu->config);
        memcpy(id, cpu->config->id, sizeof id);
    }

    s->Bytes(id, sizeof id);

    if (s->IsLoading()) {
        if (!cpu->config || memcmp(id, cpu->config->id, sizeof id) != 0) {
            char wanted[9] = {}, got[9] = {};
            memcpy(got, id, 8);
            if (cpu->config) {
                memcpy(wanted, cpu->config->id, 8);
            }

            s->SetError(std::string("saved state has '") + got +
                        "' CPU, expected '" + wanted + "'");
            return;
        }
    }

    VisitFn(&cpu->tfn, s);
    VisitFn(&cpu->ifn, s);

    s->U16(&cpu->abus.w);
    s->U8(&cpu->read);
    s->U8(&cpu->dbus);

    s->U8(&cpu->irq_flags);
    s->U8(&cpu->nmi_flags);
    s->U8(&cpu->device_irq_flags);
    s->U8(&cpu->device_nmi_flags);

    s->U16(&cpu->pc.w);
    s->U16(&cpu->s.w);
    s->U16(&cpu->ad.w);
    s->U16(&cpu->ia.w);
    s->U16(&cpu->opcode_pc.w);

    s->U8(&cpu->a);
    s->U8(&cpu->x);
    s->U8(&cpu->y);
    s->U8(&cpu->p.value);
    s->U8(&cpu->opcode);
    s->U8(&cpu->data);

    // Bitfields, so they need a byte of their own each.
    bool acarry = s->IsSaving() ? !!cpu->acarry : false;
    bool d1x1 = s->IsSaving() ? !!cpu->d1x1 : false;

    s->Bool(&acarry);
    s->Bool(&d1x1);

    if (s->IsLoading()) {
        cpu->acarry = acarry ? 1 : 0;
        cpu->d1x1 = d1x1 ? 1 : 0;
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
