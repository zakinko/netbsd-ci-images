sysctl -w ddb.lines=0 "ddb.commandonenter=ps/w; mach cpu 0; bt; mach cpu 1; bt"
LOAD=openrm.sh; . /lfs-img/pr/rmold.sh
