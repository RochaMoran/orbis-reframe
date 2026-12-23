# YuNet (ONNX)

The face detector **Create video** frames people with (`src/track/FaceDetector`):
it is shown a few moments of each clip, and shots of the rider turn to the
face it finds. Also finds a face behind an open visor. Run with OpenCV's
`cv::FaceDetectorYN` (opencv_objdetect on opencv_dnn), on the processor.

It only says where a face is; nothing is recognised, kept or sent anywhere.

- Source: OpenCV Zoo, `models/face_detection_yunet/face_detection_yunet_2023mar.onnx`
  (<https://github.com/opencv/opencv_zoo>, mirrored at
  <https://huggingface.co/opencv/face_detection_yunet>), renamed to
  `yunet.onnx`, otherwise unchanged (sha256
  `8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4`, 232 589 bytes).
- Licensed under MIT (`LICENSE-MIT`).
- W. Wu, H. Peng & S. Yu, "YuNet: A Tiny Millisecond-level Face Detector",
  Machine Intelligence Research, 2023.
