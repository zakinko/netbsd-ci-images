mkdir -p work/oops
for k in linear-1.2 r0-1.2 linear-1.0; do echo $k > work/oops/mode; TMO=120 bash lab/run.sh work/bzImage work/x86 lab/g/oops.py oops-$k 1500 work/oops/mode; done; grep -hE 'RIP|BUG|ABOUT|SURVIVED|Call Trace' -A3 out/oops-*.console | head -60
