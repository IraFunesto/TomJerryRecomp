# every piece as it goes into the files: nothing seen from its wrong side
for i in 0 1 2 3 4 5 6 7; do LINED=1 python holes.py $i 8 2>/dev/null & done; wait
