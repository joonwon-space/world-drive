@echo off
REM 엔진 Vehicle 템플릿 리소스(SportsCar)를 Content\Vehicles 로 복사. (Windows 미검증)
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set SRC=%UE_ROOT%\Templates\TemplateResources\Standard\Vehicles\Content
set DST=%~dp0..\Content\Vehicles
if not exist "%SRC%\SportsCar" (
  echo 엔진 템플릿 리소스를 찾을 수 없습니다: %SRC%
  exit /b 1
)
robocopy "%SRC%\SportsCar" "%DST%\SportsCar" /E /XF *.FBX *.fbx >nul
robocopy "%SRC%\PhysicsMaterials" "%DST%\PhysicsMaterials" /E >nul
echo 복사 완료: %DST%
exit /b 0
