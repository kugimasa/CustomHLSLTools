#include "CustomHLSLNiagaraCustomization.h"

#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLShaderUtils.h"
#include "CustomHLSLToolsStyle.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	FReply OpenIncludeFiles(const TArray<TWeakObjectPtr<UObject>>& Nodes)
	{
		TArray<FString> Files;
		TArray<FText> Problems;
		bool bHasAnyInclude = false;

		for (const TWeakObjectPtr<UObject>& Node : Nodes)
		{
			for (const FString& VirtualPath : CustomHLSLNiagara::GetVirtualIncludePaths(Node.Get()))
			{
				bHasAnyInclude = true;

				FText Error;
				const FString File = CustomHLSLTools::ResolveVirtualShaderPath(VirtualPath, Error);
				if (File.IsEmpty())
				{
					Problems.Add(Error);
				}
				else
				{
					Files.AddUnique(File);
				}
			}
		}

		if (!bHasAnyInclude)
		{
			CustomHLSLTools::ShowNotification(
				LOCTEXT("NoIncludes", "Add a path such as /Project/MyFunc.ush to 'Virtual Include File Paths' first."), false);
			return FReply::Handled();
		}

		for (const FText& Problem : Problems)
		{
			CustomHLSLTools::ShowNotification(Problem, false);
		}

		if (Files.Num() > 0 && !CustomHLSLTools::OpenFilesInExternalEditor(Files))
		{
			CustomHLSLTools::ShowNotification(
				LOCTEXT("OpenFailed", "Failed to open the file. Check the open mode in Editor Preferences > Plugins > Custom HLSL Tools."), false);
		}
		return FReply::Handled();
	}
}

TSharedRef<IDetailCustomization> FCustomHLSLNiagaraCustomization::MakeInstance()
{
	return MakeShared<FCustomHLSLNiagaraCustomization>();
}

void FCustomHLSLNiagaraCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Nodes;
	DetailBuilder.GetObjectsBeingCustomized(Nodes);

	// The node declares its HLSL properties in the "HLSL" category.
	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory("HLSL");

	Category.AddCustomRow(LOCTEXT("PluginHeaderRow", "Custom HLSL Tools"))
	.WholeRowContent()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 2.0f, 6.0f, 2.0f)
		[
			SNew(SImage)
			.Image(CustomHLSLToolsStyle::Get().GetBrush(CustomHLSLToolsStyle::PluginIconName))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFontBold())
			.Text(LOCTEXT("PluginHeader", "Custom HLSL Tools"))
		]
	];

	Category.AddCustomRow(LOCTEXT("ExternalEditorRow", "External Editor"))
	.WholeRowContent()
	[
		SNew(SButton)
		.HAlign(HAlign_Center)
		.Text(LOCTEXT("OpenInExternalEditor", "Open Include Files in External Editor"))
		.ToolTipText(LOCTEXT("OpenInExternalEditorTooltip", "Opens every file listed in 'Virtual Include File Paths' with the editor configured in Editor Preferences > Plugins > Custom HLSL Tools."))
		.OnClicked_Lambda([Nodes]()
		{
			return OpenIncludeFiles(Nodes);
		})
	];
}

#undef LOCTEXT_NAMESPACE
