import numpy as np
import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation, FFMpegWriter

def load_blocks(filename):
    blocks = []
    current = []

    with open(filename) as f:
        for line in f:
            line = line.strip()
            if not line:
                if current:
                    blocks.append(np.array(current, float))
                    current = []
                continue

            if line.startswith("#"):
                continue

            x, y, z = map(float, line.split()[:3])
            current.append((x, y, z))

    if current:
        blocks.append(np.array(current, float))

    return blocks


blocks = load_blocks("data.dat")

fig = plt.figure()
ax = fig.add_subplot(111, projection='3d')

ax.set_xlim(-100, 100)
ax.set_ylim(-100, 100)
ax.set_zlim(-100, 100)

scatter = ax.scatter([], [], [], s=1, c="black")

def update(i):
    pts = blocks[i]
    scatter._offsets3d = (pts[:,0], pts[:,1], pts[:,2])
    ax.set_title(f"Frame {i}")
    return scatter,

ani = FuncAnimation(fig, update, frames=len(blocks), interval=30, blit=False)

# ---- FAST OUTPUT (NO PNGs) ----
writer = FFMpegWriter(fps=30, bitrate=1800)
ani.save("output.mp4", writer=writer)

print("Saved output.mp4")