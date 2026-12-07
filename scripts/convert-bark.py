# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy", "constriction==0.5.0"]
# ///
"""Convert an Underdog Bark 3.0 model.bark to a whisper.cpp parakeet ggml file.

Bark 3.0 is a finetune of parakeet-tdt-0.6b-v3 stored as HF transformers
tensors. The mel filterbank, window, TDT durations and vocab are not in it, so
they come from a stock parakeet-tdt-0.6b-v3 ggml file (any quantization).
Writes f16 like whisper.cpp's convert-parakeet-to-ggml.py; quantize after with
parakeet-quantize.

  uv run scripts/convert-bark.py <dir with model.bark + bark_loader.py> \
      models/ggml-parakeet-tdt-0.6b-v3-q8_0.bin out-f16.bin
"""

import re
import struct
import sys
from pathlib import Path

import numpy as np

bark_dir, template, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
sys.path.insert(0, str(bark_dir))
from bark_loader import load_state_dict  # noqa: E402

# Same as transformers' parakeet convert_nemo_to_hf.py: NeMo name -> HF name.
NEMO_TO_HF = {
    r"encoder\.pre_encode\.conv\.": "encoder.subsampling.layers.",
    r"encoder\.pre_encode\.out\.": "encoder.subsampling.linear.",
    r"encoder\.pos_enc\.": "encoder.encode_positions.",
    r"encoder\.layers\.(\d+)\.conv\.batch_norm\.": r"encoder.layers.\1.conv.norm.",
    r"linear_([kv])": r"\1_proj",
    r"linear_out": "o_proj",
    r"linear_q": "q_proj",
    r"pos_bias_([uv])": r"bias_\1",
    r"linear_pos": "relative_k_proj",
    r"decoder\.prediction\.embed\.": "decoder.embedding.",
    r"decoder\.prediction\.dec_rnn\.lstm\.": "decoder.lstm.",
    r"joint\.enc\.": "encoder_projector.",
    r"joint\.pred\.": "decoder.decoder_projector.",
    r"joint\.joint_net\.2\.": "joint.head.",
}
LSTM = "decoder.prediction.dec_rnn.lstm."
# ggml type -> (block bytes, block elements); only types a parakeet file uses.
BLOCK = {0: (4, 1), 1: (2, 1), 2: (18, 32), 3: (20, 32), 6: (22, 32), 7: (24, 32), 8: (34, 32)}


def hf_name(nemo):
    for pattern, repl in NEMO_TO_HF.items():
        nemo = re.sub(pattern, repl, nemo)
    return nemo


def lstm_gates(a):
    # PyTorch [i, f, g, o] -> [i, f, o, g], as convert-parakeet-to-ggml.py does.
    h = a.shape[0] // 4
    return np.concatenate([a[:h], a[h : 2 * h], a[3 * h :], a[2 * h : 3 * h]])


def ggml_data(name, nemo, sd):
    """The tensor convert-parakeet-to-ggml.py would write for this name."""
    if name.startswith(LSTM + "bias_h_l"):
        layer = name.rsplit("_l", 1)[1]
        hf = hf_name(LSTM) + "bias_"
        a = sd[f"{hf}hh_l{layer}"].astype(np.float32) + sd[f"{hf}ih_l{layer}"]
        return lstm_gates(a)
    a = sd[hf_name(nemo)]
    if not (a.ndim == 4 and "conv" in name and "weight" in name):
        a = a.squeeze()
    if name.startswith(LSTM):
        a = lstm_gates(a)
    if "pre_encode.conv" in name and "bias" in name and a.ndim == 1:
        a = a.reshape(1, -1, 1, 1)
    return a


def f32_only(name, a):
    return (
        a.ndim < 2
        or "bias" in name
        or "norm" in name
        or ("pre_encode.conv" in name and a.ndim == 4)
        or "depthwise_conv.weight" in name
    )


sd, _ = load_state_dict(bark_dir / "model.bark", as_numpy=True)
used = set()
src = template.open("rb")
hp = list(struct.unpack("16i", src.read(64)))
hp[7] = 1  # f16
n_mel, n_fb = struct.unpack("2i", src.read(8))
src.seek(n_mel * n_fb * 4, 1)
(n_win,) = struct.unpack("i", src.read(4))
src.seek(n_win * 4 + hp[14] * 4, 1)
(n_tok,) = struct.unpack("i", src.read(4))
for _ in range(n_tok):
    (n,) = struct.unpack("i", src.read(4))
    src.seek(n, 1)
prefix_end = src.tell()
src.seek(64)

with out.open("wb") as dst:
    dst.write(struct.pack("16i", *hp))
    dst.write(src.read(prefix_end - 64))
    copied = 0
    while head := src.read(12):
        n_dims, name_len, ttype = struct.unpack("3i", head)
        dims = struct.unpack(f"{n_dims}i", src.read(4 * n_dims))
        name = src.read(name_len).decode()
        block, per = BLOCK[ttype]
        size = int(np.prod(dims, dtype=np.int64)) // per * block
        nemo = name.replace("bias_h_l", "bias_hh_l")
        if name.endswith("num_batches_tracked"):
            # Unused at inference; keep the template's.
            dst.write(head + struct.pack(f"{n_dims}i", *dims) + name.encode())
            dst.write(src.read(size))
            copied += 1
            continue
        src.seek(size, 1)
        a = ggml_data(name, nemo, sd)
        used.update(
            [hf_name(nemo)]
            if not name.startswith(LSTM + "bias_h_l")
            else [hf_name(nemo), hf_name(nemo).replace("bias_hh", "bias_ih")]
        )
        if tuple(reversed(a.shape)) != dims:
            sys.exit(f"{name}: bark {a.shape} vs template {dims[::-1]}")
        f32 = f32_only(name, a)
        a = a.astype(np.float32 if f32 else np.float16)
        dst.write(struct.pack("3i", n_dims, name_len, 0 if f32 else 1))
        dst.write(struct.pack(f"{n_dims}i", *dims) + name.encode())
        a.tofile(dst)

left = sorted(k for k in set(sd) - used if not k.endswith("num_batches_tracked"))
if left:
    sys.exit(f"bark tensors not written: {left[:10]}")
print(f"{out}: {len(used)} tensors from bark, {copied} counters from template")
