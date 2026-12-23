# the same recording run with the kernel talking, to see where it stops
sed 's/panic=5 quiet/panic=5 hung_task_timeout_secs=30 loglevel=7/' lab/run.sh > lab/run-loud.sh; sed 's#lab/run.sh#lab/run-loud.sh#' lab/crash.sh > lab/crash-loud.sh
bash lab/crash-loud.sh r6-jb-loud '{"name": "r6-journal-back", "args": "--metadata=1.2 --level=6 --chunk=16", "n": 5, "disks": 6, "ver": "1.2", "size": 8388608, "steps": [["burst", 12, 0.35]], "meta": [1048576, 1152921504606846976], "jr": 1, "jmode": "write-back"}' || true; tail -n 150 out/r6-jb-loud-rec.console
