#pragma once

#include "CoreMinimal.h"
#include "ImageCore.h"
#include "ImageUtils.h"

namespace WorldDriveTest
{
	/** 찍은 그림이 비어 있거나 한 가지 색이 아닌지. 밝기의 흩어짐과 색의 가짓수로 본다. */
	inline bool LooksLikeAPicture(const FString& File, FString& OutSummary)
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*File, Image) || Image.SizeX < 64 || Image.SizeY < 64)
		{
			OutSummary = TEXT("그림을 읽지 못함");
			return false;
		}
		Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		const TArrayView64<const FColor> Pixels = Image.AsBGRA8();
		double Sum = 0.0, Squares = 0.0;
		int64 Count = 0;
		TSet<int32> Colors;
		for (int64 i = 0; i < Pixels.Num(); i += 37)
		{
			const FColor C = Pixels[i];
			const double Y = 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B;
			Sum += Y;
			Squares += Y * Y;
			++Count;
			Colors.Add((C.R >> 4) << 8 | (C.G >> 4) << 4 | (C.B >> 4));
		}
		const double Mean = Sum / Count, Spread = FMath::Sqrt(FMath::Max(0.0, Squares / Count - Mean * Mean));
		OutSummary = FString::Printf(TEXT("%dx%d, 밝기 %.0f, 흩어짐 %.1f, 색 %d가지"), Image.SizeX, Image.SizeY, Mean, Spread, Colors.Num());
		return Spread > 12.0 && Colors.Num() > 60;
	}
}
