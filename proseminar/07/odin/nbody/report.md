# Exercise 07

## Implementation

So my implementation is probably not ideal and if I have time I'll try to optimise it. But what it does for naive as well as barnes hut is essentially:
1. Everybody computes his share of particles normally
2. Everybody writes his computed slice into the whole state array of rank 0
3. Everybody reads the whole state array of rank 0

### Optimisation potential

- Something I could have already done for the paralellisation last week, don't send the whole state but just the updated position
- The rank 0 becomes the bottleneck, it would be better to maybe make a buffer of size 2N as a window, then each timestep one half is for the computation and the other is the buffer for communication, where each rank writes to the window of each other rank.

### Assertions

For the benchmark i tried different assertions, but as we will see in the results there is literally no difference between them here. This is likely because the bottleneck is somewhere else.

## Results

### Naive
We can see that for smaller number of cores they are pretty similar, but already at 12 ranks, we see a rather difference in performance between 2 sided. We start to plateu at 48 ranks and even get slightly worse for 96.

![](./results_naive/naive_os_runtime.png)
![](./results_naive/naive_os_strong_scaling.png)

This gets even worse for smaller problem sizes, there is a interesting diagonal, which I would explain as once the program is communication bound (which it is prett fast for small n), the one sided does worse.
![](./results_naive/naive_os_heatmap_one_sided.png)

### Barnes Hut
For barnes hut this is even worse since we are communication bound much faster. We plateu a bit at 24 and after that we get significantly worse reaching about 1s runtime, which is worse than the naive implementation with 2 sided.

![](./results_bh/bh_os_runtime.png)
![](./results_bh/bh_os_strong_scaling.png)

If we look at different problem sizes we again see how fast we are communication bound.

![](./results_bh/bh_os_heatmap_one_sided.png)


### 10000 Timesteps

For the one sided version, I currently only reach about 500 particles on a good run. Compare this to the 2 sided, where I can reach about 2000. So 4x as much. For more timesteps the worse communication becomes even more detremental.