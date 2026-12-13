/* SPDX-License-Identifier: GPL-3.0-or-later */
// Bounded static evidence for one coordinate in a PE32 image.
//@category Grepmorph
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import com.google.gson.Gson;
import ghidra.app.util.headless.HeadlessScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.symbol.*;

public class GrepmorphTrace extends HeadlessScript {
    private final Map<String, Object> result = new LinkedHashMap<>();
    private final List<String> lines = new ArrayList<>();
    private final Map<Address, Function> functions = new LinkedHashMap<>();
    private boolean limited;

    private String hex(Address a) {
        return String.format("0x%08x", a.getOffset());
    }

    private String describe(Function f) {
        return f == null ? "unresolved function" : hex(f.getEntryPoint()) + " " + f.getName();
    }

    private void emit(String line) {
        if (lines.size() >= 256) limited = true;
        else lines.add(line.substring(0, Math.min(line.length(), 240)));
    }

    private void remember(Function f) {
        if (f == null) return;
        if (functions.size() < 4) functions.put(f.getEntryPoint(), f);
        else if (!functions.containsKey(f.getEntryPoint())) limited = true;
    }

    private void references(Address target, String label) {
        ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(target);
        int seen = 0;
        while (refs.hasNext()) {
            if (++seen > 32) { limited = true; break; }
            Reference ref = refs.next();
            Address site = ref.getFromAddress();
            Instruction ins = getInstructionContaining(site);
            Function f = getFunctionContaining(site);
            emit(label + " reference to " + hex(target) + " at " + hex(site) +
                " (" + ref.getReferenceType() + ") in " + describe(f) +
                (ins == null ? " [no instruction identified]" : "  " + ins));
            remember(f);
        }
        if (seen == 0) emit("No " + label + " references discovered to " + hex(target));
    }

    private boolean direct(Reference ref) {
        RefType type = ref.getReferenceType();
        Instruction ins = getInstructionAt(ref.getFromAddress());
        return type.isCall() && !type.isComputed() && !type.isIndirect() && ins != null &&
               ins.getFlowType().isCall() && !ins.getFlowType().isComputed();
    }

    private void show(Function f) {
        emit("Function " + describe(f) + " (backend boundary)");
        ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(f.getEntryPoint());
        int seen = 0;
        while (refs.hasNext()) {
            if (++seen > 32) { limited = true; break; }
            Reference ref = refs.next();
            Address site = ref.getFromAddress();
            if (direct(ref)) emit("Caller " + describe(getFunctionContaining(site)) +
                " at " + hex(site) + " -> " + hex(f.getEntryPoint()));
            else if (ref.getReferenceType().isCall()) emit("Unresolved caller at " + hex(site));
        }
        InstructionIterator code = currentProgram.getListing().getInstructions(f.getBody(), true);
        int count = 0;
        while (code.hasNext()) {
            if (++count > 2048) { limited = true; break; }
            Instruction ins = code.next();
            if (count <= 24) emit("  " + hex(ins.getAddress()) + "  " + ins);
            if (count == 25) emit("  ... disassembly limited to 24 instructions");
            if (!ins.getFlowType().isCall()) continue;
            boolean resolved = false;
            for (Reference ref : ins.getReferencesFrom()) {
                if (!direct(ref)) continue;
                emit("Callee " + describe(getFunctionAt(ref.getToAddress())) +
                     " at " + hex(ins.getAddress()) + " -> " + hex(ref.getToAddress()));
                resolved = true;
            }
            if (!resolved) emit("Unresolved call at " + hex(ins.getAddress()));
        }
    }

    private String analyse(String kind, long value) throws Exception {
        if (analysisTimeoutOccurred()) return "analysis timeout";
        if (!currentProgram.getExecutableFormat().contains("Portable Executable") ||
            !currentProgram.getLanguageID().toString().startsWith("x86:LE:32:"))
            return "unsupported image (expected x86 PE32)";
        Memory memory = currentProgram.getMemory();
        Address base = currentProgram.getImageBase();
        Address target;
        if (kind.equals("file")) {
            List<Address> matches = memory.locateAddressesForFileOffset(value);
            if (matches.isEmpty()) return "unmapped file offset";
            if (matches.size() != 1) return "ambiguous file mapping";
            target = matches.get(0);
        } else {
            long va = kind.equals("rva") ? base.getOffset() + value : value;
            if (va > 0xffffffffL) return "address exceeds image address space";
            target = base.getAddressSpace().getAddress(va);
        }
        if (!target.getAddressSpace().equals(base.getAddressSpace()) ||
            target.getOffset() < base.getOffset() || !memory.contains(target))
            return "unmapped or overlay address";
        var source = memory.getAddressSourceInfo(target);
        long offset = source == null ? -1 : source.getFileOffset();
        if (kind.equals("file") && offset != value) return "inconsistent file mapping";
        result.put("base", base.getOffset());
        result.put("va", target.getOffset());
        result.put("file", offset);
        Function owner = getFunctionContaining(target);
        if (owner != null) {
            emit("Containing function " + describe(owner));
            remember(owner);
        } else if (getInstructionContaining(target) != null) emit("Unresolved function boundary");
        references(target, "direct");
        Data object = currentProgram.getListing().getDefinedDataContaining(target);
        if (object != null && !target.equals(object.getAddress()))
            references(object.getAddress(), "containing object");
        for (Function f : functions.values()) show(f);
        if (functions.isEmpty()) emit("No referencing function identified");
        return "ok";
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        long value = Long.parseLong(args[1]);
        result.put("schema", "grepmorph.trace.v1");
        result.put("sha256", currentProgram.getExecutableSHA256());
        result.put("kind", args[0]);
        result.put("value", value);
        result.put("status", analyse(args[0], value));
        result.put("limited", limited);
        result.put("lines", lines);
        Files.writeString(Path.of(args[2]), new Gson().toJson(result));
    }
}
