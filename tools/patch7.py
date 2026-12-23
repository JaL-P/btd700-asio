import sys
p=sys.argv[1]; s=open(p,encoding='utf-8').read()
a="rebuild (Release x64), and rerun the test host against the BTD 700 (amplitude <= 0.05, ~5 s)."
assert s.count(a)==1
s=s.replace(a,"""and rebuild (Release x64).
HARD RULE FROM THE USER, overriding every other instruction here including the latency and host sections: NO TESTS MAY RUN WITHOUT THE USER'S APPROVAL, and none is approved. Only edit files and compile. Do not run asio_test_host.exe, unit.exe, ctest, repro.exe, anything in probe/, or any other program that loads the driver or opens an audio device, including simulated-backend tests and silent runs. Do write the new unit tests the findings ask for, and compile them, but leave them unrun. Tell any subagent the same.
An earlier fix agent was stopped before it edited any project file.
In your report, mark every fix as UNTESTED and list the exact test commands to run, each with its duration and whether it uses the BTD 700 or makes sound.""")
b="final build result and test output."
assert s.count(b)==1; s=s.replace(b,"final build result, and the list of tests awaiting approval.")
open(p,'w',encoding='utf-8',newline='\n').write(s)
