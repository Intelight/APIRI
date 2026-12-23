#!/bin/sh
# fio_cmp_report.sh - side-by-side comparison of two fio_cmp runs stored in one CSV file.
#
#   fio_cmp -l kernel -o results.csv        (kernel driver loaded, its libfio.so)
#   fio_cmp -l shm    -o results.csv        (fioman running, fioman's libfio.so first in LD_LIBRARY_PATH)
#   fio_cmp_report.sh results.csv kernel shm
#
# "speedup" is arranged so that ABOVE 1.00 ALWAYS MEANS THE SECOND BUILD IS BETTER:
#   latency columns  first / second     (lower latency -> bigger number)
#   calls/s          second / first
# If a label was run more than once, the last run of each test is used.
# Plain sh + awk, so it runs on a busybox target and on any host, with no FIO library installed.
[ $# -eq 3 ] || { echo "usage: $0 results.csv labelA labelB" >&2; exit 2; }
[ -r "$1" ] || { echo "$0: cannot read $1" >&2; exit 2; }

awk -F, -v A="$2" -v B="$3" '
NR == 1 { next }                                   # header: label,test,n,calls_per_s,mean_us,p50_us,p99_us,max_us,cpu_us,errors
{
    k = $1 SUBSEP $2
    rate[k] = $4; mean[k] = $5; p99[k] = $7; cpu[k] = $9; err[k] = $10
    if ($1 == A && !($2 in seen)) { seen[$2] = 1; order[++n] = $2 }
    have[$1] = 1
}
function lat(a, b)  { return (a + 0 > 0 && b + 0 > 0) ? sprintf("%.2f", a / b) : "-" }
function rte(a, b)  { return (a + 0 > 0 && b + 0 > 0) ? sprintf("%.2f", b / a) : "-" }
END {
    if (!have[A]) { print "no rows for label \"" A "\"" > "/dev/stderr"; exit 1 }
    if (!have[B]) { print "no rows for label \"" B "\"" > "/dev/stderr"; exit 1 }
    printf "%-34s | %9s %9s %7s | %9s %9s %7s | %10s %10s %7s | %8s %8s\n", "", "mean us", "mean us", "", "p99 us", "p99 us", "", "calls/s", "calls/s", "", "cpu us", "cpu us"
    printf "%-34s | %9s %9s %7s | %9s %9s %7s | %10s %10s %7s | %8s %8s\n", "test", A, B, "speedup", A, B, "speedup", A, B, "speedup", A, B
    for (i = 1; i <= n; i++) {
        t = order[i]; ka = A SUBSEP t; kb = B SUBSEP t
        if (!(kb in mean)) { printf "%-34s | (not run in %s)\n", t, B; continue }
        printf "%-34s | %9.2f %9.2f %7s | %9.2f %9.2f %7s | %10.0f %10.0f %7s | %8.2f %8.2f", t, mean[ka], mean[kb], lat(mean[ka], mean[kb]),
               p99[ka], p99[kb], lat(p99[ka], p99[kb]), rate[ka], rate[kb], rte(rate[ka], rate[kb]), cpu[ka], cpu[kb]
        if (err[ka] + err[kb] > 0) printf "   errors: %s / %s", err[ka], err[kb]
        printf "\n"
    }
    print ""
    print "speedup above 1.00 = " B " is better than " A ".  Calls are timed one by one, so each includes ~30 ns of clock overhead."
    print "cpu us = CPU the application itself spent per call.  With the kernel driver the handler runs in the caller (counted);"
    print "with fioman it runs in the daemon (not counted here).  notify_latency measures about one 10 Hz frame period (100 ms):"
    print "compare it for correctness, not speed."
}' "$1"
