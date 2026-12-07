#pragma once

#include "Templates/SharedPointer.h"

class SWidget;
class UDebugSkelMeshComponent;

TSharedRef<SWidget> MakeAMEForwardJogPosePanel(UDebugSkelMeshComponent* SourcePreview);

void RegisterAMEForwardJogApply();
void UnregisterAMEForwardJogApply();
