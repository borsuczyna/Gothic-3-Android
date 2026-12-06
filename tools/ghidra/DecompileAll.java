// Writes the decompiled C of every function of the program to <out>/<program>.c
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.io.*;
public class DecompileAll extends GhidraScript {
  @Override public void run() throws Exception {
    String out = getScriptArgs().length>0 ? getScriptArgs()[0] : "/tmp";
    DecompInterface d = new DecompInterface();
    d.openProgram(currentProgram);
    try (PrintWriter w = new PrintWriter(new FileWriter(out+"/"+currentProgram.getName()+".c"))) {
      for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
        if (monitor.isCancelled()) break;
        DecompileResults r = d.decompileFunction(f, 60, monitor);
        w.println("// ==== " + f.getEntryPoint() + " " + f.getName());
        if (r != null && r.decompileCompleted()) w.println(r.getDecompiledFunction().getC());
        else w.println("// (failed)");
      }
    }
  }
}
