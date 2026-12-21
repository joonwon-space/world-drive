@echo off
rem Cesium for Unreal v2.32.0 (UE 5.8, 약 1.2 GB) 을 받아 SHA-256 확인 후
rem 엔진의 Engine\Plugins\Marketplace\CesiumForUnreal 에 설치한다 (Fab/런처 설치와 같은 위치).
rem Program Files 아래 엔진이면 관리자 권한 명령 프롬프트가 필요할 수 있다. Fab 으로 설치해도 된다.
rem Windows 미검증. Windows 10 이상 기본 포함된 curl, tar, certutil 사용.
setlocal enabledelayedexpansion
set VERSION=v2.32.0
set ASSET=CesiumForUnreal-58-%VERSION%.zip
set SHA256=9d87774452fa89e4a024958eb8d06a0ffcbeb31f03d66ba9dddcb208d7d58885
set URL=https://github.com/CesiumGS/cesium-unreal/releases/download/%VERSION%/%ASSET%
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set INSTALL_DIR=%UE_ROOT%\Engine\Plugins\Marketplace
set DST=%INSTALL_DIR%\CesiumForUnreal

if exist "%DST%\CesiumForUnreal.uplugin" (
  echo 이미 설치됨: %DST%
  exit /b 0
)
set TMPZIP=%TEMP%\%ASSET%
curl -fL --retry 3 -o "%TMPZIP%" "%URL%" || exit /b 1
for /f "skip=1 tokens=* delims=" %%h in ('certutil -hashfile "%TMPZIP%" SHA256') do (
  if not defined GOT set GOT=%%h
)
set GOT=%GOT: =%
if /i not "%GOT%"=="%SHA256%" (
  echo SHA-256 불일치: %GOT%
  del "%TMPZIP%"
  exit /b 1
)
if not exist "%INSTALL_DIR%" mkdir "%INSTALL_DIR%" || exit /b 1
tar -xf "%TMPZIP%" -C "%INSTALL_DIR%" || exit /b 1
del "%TMPZIP%"
echo 설치 완료: %DST%
