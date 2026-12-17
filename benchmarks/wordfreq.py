syllables = ["ka", "ro", "mi", "su", "te", "no", "ha", "ru"]
seed = 12345
counts = {}
for _ in range(300000):
    w = ""
    for _ in range(3):
        seed = (seed * 1103515245 + 12345) % 2147483648
        w = w + syllables[(seed // 65536) % 8]
    counts[w] = counts.get(w, 0) + 1
best, best_n = "", 0
for w in sorted(counts):
    if counts[w] > best_n:
        best, best_n = w, counts[w]
print(f"{len(counts)} {best} {best_n}")
