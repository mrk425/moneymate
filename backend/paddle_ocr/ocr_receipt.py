# Runs PaddleOCR on a single image and prints the raw detected text boxes
# (text + pixel bounding box) as JSON on stdout. Row/column reconstruction
# is left to the caller - this script's only job is detection + recognition.

import json
import os
import sys

import numpy as np
from PIL import Image
from paddleocr import PaddleOCR

# Receipt photos from phones commonly come in well above this (e.g.
# 3024x4032); at full resolution the text-detection model has been observed
# to crash outright (RuntimeError from the native inference runner) rather
# than just running slow. Downscaling first also sidesteps relying on
# paddleocr's own image loader for formats like .webp - PIL decodes it and
# hands over a plain RGB array instead.
MAX_DIMENSION = 2000

_ocr = None


def load_image(image_path):
    img = Image.open(image_path).convert("RGB")
    if max(img.size) > MAX_DIMENSION:
        img.thumbnail((MAX_DIMENSION, MAX_DIMENSION), Image.LANCZOS)
    return np.array(img)


def get_ocr():
    global _ocr
    if _ocr is None:
        # Phone photos of receipts are rarely shot dead-on - orientation
        # classification + unwarping correct rotation/perspective/curl before
        # detection runs.
        _ocr = PaddleOCR(
            use_doc_orientation_classify=True,
            use_doc_unwarping=True,
            use_textline_orientation=True,
            text_detection_model_name="PP-OCRv5_mobile_det",
            text_recognition_model_name="PP-OCRv5_mobile_rec",
        )
    return _ocr


# PaddleOCR's native (C++) backend writes its own diagnostic lines straight
# to the process's stdout file descriptor, bypassing Python's sys.stdout.
# The only way to keep those lines out of the JSON protocol is to redirect
# real fd 1 to devnull during model load/inference, then restore it.
class SuppressNativeStdout:
    def __enter__(self):
        self._devnull_fd = os.open(os.devnull, os.O_WRONLY)
        self._saved_fd = os.dup(1)
        os.dup2(self._devnull_fd, 1)
        return self

    def __exit__(self, *exc_info):
        os.dup2(self._saved_fd, 1)
        os.close(self._devnull_fd)
        os.close(self._saved_fd)


def boxes_from_image(image_path):
    with SuppressNativeStdout():
        ocr = get_ocr()
        results = ocr.predict(load_image(image_path))

        boxes = []
        for page in results:
            texts = page["rec_texts"]
            scores = page["rec_scores"]
            polys = page["rec_polys"]
            for text, score, poly in zip(texts, scores, polys):
                xs = [float(p[0]) for p in poly]
                ys = [float(p[1]) for p in poly]
                boxes.append(
                    {
                        "text": text,
                        "score": float(score),
                        "x0": min(xs),
                        "x1": max(xs),
                        "y0": min(ys),
                        "y1": max(ys),
                    }
                )
    return boxes


def main():
    # One-shot CLI mode for manual testing only; the app uses ocr_server.py.
    if len(sys.argv) != 2:
        print(json.dumps({"error": "usage: ocr_receipt.py <image_path>"}), file=sys.stderr)
        sys.exit(1)

    boxes = boxes_from_image(sys.argv[1])
    print(json.dumps({"boxes": boxes}))


if __name__ == "__main__":
    main()
