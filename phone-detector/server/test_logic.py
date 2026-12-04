"""Offline check of focus_logic with fake detections (no camera needed)."""
from focus_logic import Focus

FPS = 10
f = Focus()
t = 0.0
f.toggle(t)


def run(seconds, in_hand, person=True):
    global t
    levels = set()
    for _ in range(int(seconds * FPS)):
        t += 1 / FPS
        f.update(in_hand, person, t, 1 / FPS)
        levels.add(f.level)
    return sorted(levels), f.state


print("focused 5s     ", run(5, False))
print("quick check 2s ", run(2, True))
print("put down 2s    ", run(2, False), "pickups", f.pickups)
print("scroll 25s     ", run(25, True))
print("put down 2s    ", run(2, False), "pickups", f.pickups, "longest", round(f.longest, 1))
print("walk away 7s   ", run(7, False, person=False))
print("back 2s        ", run(2, False))
print("distracted_s   ", round(f.distracted_s, 1), "events", f.events)
