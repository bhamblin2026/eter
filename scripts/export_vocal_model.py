#!/usr/bin/env python3
"""Builds resources/models/vocal.bin (the singing detector behind the intro detection) from the published
EfficientSED checkpoint "fmn04_strong.pt" (MIT, https://github.com/theMoro/EfficientSED, release v0.0.1).

    python3 scripts/export_vocal_model.py fmn04_strong.pt resources/models/vocal.bin

Needs PyTorch, only for this conversion; Éter itself runs the network with its own code (src/audio/VocalNet.cpp).
Batch normalisation is folded into the convolutions, only the classes listed below are kept from the output
layer, and the weights are stored as 16-bit floats.

File: "ETVN", then little-endian int32 values: format version, number of layers; then for each layer its type,
its parameters and its weights (float16, padded to 4 bytes):
  1 full convolution (1 input channel): out, kernel, stride, activation | weights, bias
  2 depthwise convolution: channels, kernel, stride in frequency, stride in time, activation | weights, bias
  3 pointwise convolution: in, out, activation | weights, bias
  4 squeeze-and-excitation: channels, squeezed | w1, b1, w2, b2
  5 start of a block with a shortcut   6 end of it (adds the saved input)
  7 output: in, classes | weights, bias
Activation: 0 none, 1 ReLU, 2 hard swish.
"""
import struct
import sys

import torch

# Index in the 447 classes of AudioSet Strong (training set, alphabetical). The order is VocalNet::Class.
CLASSES = [("Female singing", 156), ("Male singing", 237), ("Child singing", 77), ("Singing", 327), ("Rapping", 292),
           ("Synthetic singing", 373), ("Choir", 85), ("Chant", 73), ("Humming", 212), ("Yodeling", 444),
           ("Speech", 353), ("Female speech", 157), ("Male speech", 238), ("Whispering", 424)]
F_STRIDE = (1, 2, 2, 1, 1, 2, 1, 2, 1, 1, 2, 1, 1, 1, 2)
T_STRIDE = (1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1)
SE_BLOCKS = (3, 4, 5, 10, 11, 12, 13, 14)
RELU, HSWISH = 1, 2

sd = {k[len("net."):]: v.double() for k, v in torch.load(sys.argv[1], map_location="cpu", weights_only=True).items()}
out = []
count = 0


def layer(kind, params, *tensors):
    global count
    count += 1
    out.append(struct.pack("<i%di" % len(params), kind, *params))
    for t in tensors:
        b = t.reshape(-1).to(torch.float16).numpy().astype("<f2").tobytes()
        out.append(b + b"\0" * (-len(b) % 4))


def fused(prefix):
    w, g, b = sd[prefix + ".0.weight"], sd[prefix + ".1.weight"], sd[prefix + ".1.bias"]
    m, v = sd[prefix + ".1.running_mean"], sd[prefix + ".1.running_var"]
    s = g / torch.sqrt(v + 0.001)
    return w * s[:, None, None, None], b - m * s


F = "model.features."
w, b = fused(F + "0")
layer(1, (w.shape[0], 3, 2, HSWISH), w, b)
for i in range(15):
    p = F + "%d.block." % (i + 1)
    act = HSWISH if i >= 6 else RELU
    n = 1 + max(int(k[len(p):].split(".")[0]) for k in sd if k.startswith(p))
    conv = [k for k in range(n) if p + "%d.0.weight" % k in sd]
    first, last = sd[p + "%d.0.weight" % conv[0]], sd[p + "%d.0.weight" % conv[-1]]
    inp = first.shape[1] if len(conv) == 3 else first.shape[0]
    res = F_STRIDE[i] == 1 and T_STRIDE[i] == 1 and inp == last.shape[0]
    if res:
        layer(5, ())
    if len(conv) == 3:
        w, b = fused(p + "%d" % conv[0])
        layer(3, (w.shape[1], w.shape[0], act), w, b)
    w, b = fused(p + "%d" % conv[-2])
    layer(2, (w.shape[0], w.shape[2], F_STRIDE[i], T_STRIDE[i], act), w, b)
    se = p + "%d.conc_se_layers.0." % (conv[-2] + 1)
    assert (se + "fc1.weight" in sd) == (i in SE_BLOCKS)
    if i in SE_BLOCKS:
        w1 = sd[se + "fc1.weight"]
        layer(4, (w1.shape[1], w1.shape[0]), w1, sd[se + "fc1.bias"], sd[se + "fc2.weight"], sd[se + "fc2.bias"])
    w, b = fused(p + "%d" % conv[-1])
    layer(3, (w.shape[1], w.shape[0], 0), w, b)
    if res:
        layer(6, ())
w, b = fused(F + "16")
layer(3, (w.shape[1], w.shape[0], HSWISH), w, b)
idx = [i for _, i in CLASSES]
w, b = sd["strong_head.weight"][idx], sd["strong_head.bias"][idx]
layer(7, (w.shape[1], w.shape[0]), w, b)
data = b"".join(out)
with open(sys.argv[2], "wb") as f:
    f.write(b"ETVN" + struct.pack("<ii", 1, count) + data)
print("%s: %d layers, %d bytes" % (sys.argv[2], count, 12 + len(data)))
