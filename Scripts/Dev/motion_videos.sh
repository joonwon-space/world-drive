#!/bin/bash
# gpu-motion 의 이어진 그림(<자리>_<판>_move_<자른 자리>_01~64.png)을 영상으로 묶는다 (WD-079). Windows 에서 가져온 폴더에도 쓴다.
#   ./Scripts/Dev/motion_videos.sh <폴더>     → <폴더>/video/<자리>_<판>_<자른 자리>.mp4  (초당 60프레임, 네 번 되풀이)
# ffmpeg 가 없으면 아무것도 만들지 않고 0 으로 끝난다 (그림과 숫자는 그대로 있다).
set -uo pipefail
RUN="${1:?폴더를 주세요}"
command -v ffmpeg > /dev/null || { echo "ffmpeg 가 없어 영상은 만들지 않습니다."; exit 0; }
mkdir -p "$RUN/video"
N=0
for F in "$RUN"/*_move_*_01.png; do
  [ -s "$F" ] || { echo "이어진 그림이 없습니다: $RUN"; exit 1; }
  STEM="${F%_01.png}"; NAME="$(basename "$STEM")"
  ffmpeg -nostdin -loglevel error -y -stream_loop 3 -framerate 60 -i "${STEM}_%02d.png" -c:v libx264 -crf 12 -preset slow -pix_fmt yuv420p "$RUN/video/${NAME/_move_/_}.mp4" || exit 1
  N=$((N + 1))
done
echo "영상 ${N}개: $RUN/video"
