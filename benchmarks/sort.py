seed = 42
xs = []
for _ in range(1000000):
    seed = (seed * 1103515245 + 12345) % 2147483648
    xs.append(seed)
xs.sort()
print(f"{xs[0]} {xs[500000]} {xs[999999]}")
