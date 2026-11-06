# NagramX local transcription model catalog

Model weights are **not** bundled with the application. The user explicitly chooses a model in settings before NagramX downloads it.

- Repository: `https://huggingface.co/ggerganov/whisper.cpp`
- Pinned revision: `5359861c739e955e79d9a303bcbc70fb988958b1`
- Upstream model family: OpenAI Whisper
- License: MIT

| NagramX id | File | Bytes | SHA-256 |
|---|---|---:|---|
| `tiny-q5_1` | `ggml-tiny-q5_1.bin` | 32152673 | `818710568da3ca15689e31a743197b520007872ff9576237bda97bd1b469c3d7` |
| `base-q5_1` | `ggml-base-q5_1.bin` | 59707625 | `422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898` |
| `small-q5_1` | `ggml-small-q5_1.bin` | 190085487 | `ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb` |
| `large-v3-turbo-q5_0` | `ggml-large-v3-turbo-q5_0.bin` | 574041195 | `394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2` |

The application downloads from `/resolve/<pinned-revision>/<file>` and accepts the file only after exact size and SHA-256 verification. Installed files are re-verified before their first use in each process (and again after any file change); invalid downloads or installed files are deleted.

Selecting the local provider never falls back to Telegram, Workers AI, Gemini, or an OpenAI-compatible endpoint. Network access in this flow is limited to a model download explicitly started by the user.
