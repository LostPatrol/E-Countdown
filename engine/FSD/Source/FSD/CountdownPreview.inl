// Render the authored text widget with the measured stock bar size and default asset tint.

// Matches the cooked hold HUD's serialized default fill and 16-unit brush height.
const FLinearColor PreviewFill(0.713726f, 0.741176f, 0.529412f, 1.0f);
constexpr float PreviewBarWidth = 150.0f;
constexpr float PreviewBarHeight = 16.0f;

// Produce a clean 3x crop of an offline UMG fixture for visual inspection.
bool RenderPreview(const FString& Path)
{
    if (!FSlateApplication::IsInitialized())
    {
        auto& Module = FModuleManager::LoadModuleChecked<ISlateRHIRendererModule>(TEXT("SlateRHIRenderer"));
        FSlateApplication::InitializeAsStandaloneApplication(Module.CreateSlateRHIRenderer());
    }
    auto* Class = LoadClass<UUserWidget>(nullptr, TEXT("/Game/ECountdown/WBP_Countdown.WBP_Countdown_C"));
    if (!Class)
    {
        UE_LOG(LogTemp, Error, TEXT("Compile the preview's widget before rendering it."));
        return false;
    }
    auto* Label = NewObject<UUserWidget>(GetTransientPackage(), Class);
    Label->Initialize();
    auto* Caption = Cast<UTextBlock>(Label->WidgetTree ? Label->WidgetTree->RootWidget : nullptr);
    if (!Caption)
    {
        UE_LOG(LogTemp, Error, TEXT("Preview could not initialize the authored label."));
        return false;
    }
    Caption->SetText(FText::FromString(TEXT("12.3s")));
    Label->SetColorAndOpacity(PreviewFill);

    auto* Progress = NewObject<UProgressBar>();
    FProgressBarStyle Style;
    Style.BackgroundImage = FSlateColorBrush(FLinearColor(0.0f, 0.0f, 0.0f, 0.8f));
    Style.FillImage = FSlateColorBrush(FLinearColor::White);
    Style.BackgroundImage.ImageSize = FVector2D(PreviewBarHeight);
    Style.FillImage.ImageSize = FVector2D(PreviewBarHeight);
    Progress->WidgetStyle = Style;
    Progress->SetFillColorAndOpacity(PreviewFill);
    Progress->SetPercent(0.18f);

    auto* Action = NewObject<UTextBlock>();
    Action->SetFont(Caption->Font);
    Action->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    Action->SetText(FText::FromString(TEXT("REPAIR")));

    const FSlateColorBrush Backdrop(FLinearColor(0.026f, 0.029f, 0.034f, 1.0f));
    const auto Content = SNew(SBorder).BorderImage(&Backdrop).HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 3.0f)
            [ Action->TakeWidget() ]
            + SVerticalBox::Slot().AutoHeight()
            [ SNew(SBox).WidthOverride(PreviewBarWidth).HeightOverride(PreviewBarHeight) [ Progress->TakeWidget() ] ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 1.0f, 0.0f, 0.0f)
            [ Label->TakeWidget() ]
        ];

    constexpr float Scale = 3.0f; // Show the small HUD label at readable review scale.
    const FVector2D Extent(720.0f, 300.0f);
    auto* Target = FWidgetRenderer::CreateTargetFor(Extent, TF_Bilinear, true);
    auto* Renderer = new FWidgetRenderer(true, true);
    Renderer->DrawWidget(Target, Content, Scale, Extent, 0.0f);
    FlushRenderingCommands();
    TArray<FColor> Pixels;
    const bool bRead = Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
    BeginCleanup(Renderer);
    if (!bRead || Pixels.Num() != static_cast<int32>(Extent.X * Extent.Y)) return false;

    TArray<uint8> PNG;
    FImageUtils::CompressImageArray(static_cast<int32>(Extent.X), static_cast<int32>(Extent.Y), Pixels, PNG);
    return FFileHelper::SaveArrayToFile(PNG, *Path);
}
