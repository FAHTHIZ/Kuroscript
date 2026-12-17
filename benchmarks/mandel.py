inside = 0
for py in range(400):
    for px in range(400):
        cx = px / 200.0 - 1.5
        cy = py / 200.0 - 1.0
        x = y = 0.0
        i = 0
        while i < 100 and x * x + y * y <= 4.0:
            x, y = x * x - y * y + cx, 2.0 * x * y + cy
            i += 1
        if i == 100:
            inside += 1
print(inside)
