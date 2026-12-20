#include "CustomHLSLNiagaraCustomization.h"

#include "CustomHLSLNiagaraConvert.h"
#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraInline.h"
#include "CustomHLSLNiagaraSetup.h"
#include "CustomHLSLShaderUtils.h"
#include "CustomHLSLToolsStyle.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IPropertyUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "ScopedTransaction.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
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
			TArray<FString> VirtualPaths = CustomHLSLNiagara::GetVirtualIncludePaths(Node.Get());
			const FString SyncedPath = CustomHLSLNiagara::GetSyncedSourcePath(Node.Get());
			if (!SyncedPath.IsEmpty())
			{
				VirtualPaths.AddUnique(SyncedPath);
			}

			for (const FString& VirtualPath : VirtualPaths)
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
				LOCTEXT("NoIncludes", "Create a shader file first, or add a path such as /Project/MyFunc.ush to 'Virtual Include File Paths'."), false);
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

	void Refresh(const TWeakPtr<IPropertyUtilities>& PropertyUtilities)
	{
		if (TSharedPtr<IPropertyUtilities> Utilities = PropertyUtilities.Pin())
		{
			Utilities->ForceRefresh();
		}
	}

	FReply CreateShaderFile(const TWeakObjectPtr<UObject>& Node, const FString& RelativeName, bool bInline, const TWeakPtr<IPropertyUtilities>& PropertyUtilities)
	{
		if (!Node.IsValid())
		{
			return FReply::Handled();
		}

		FText Error;
		FScopedTransaction Transaction(LOCTEXT("CreateShaderTransaction", "Create Shader File and Set Up Custom Hlsl Node"));
		if (bInline ? CustomHLSLNiagara::CreateInlineFile(Node.Get(), RelativeName, Error) : CustomHLSLNiagara::CreateShaderFile(Node.Get(), RelativeName, Error))
		{
			CustomHLSLTools::ShowNotification(LOCTEXT("ShaderCreated", "Created the shader file and set up the Custom Hlsl node."), true);
			Refresh(PropertyUtilities);
		}
		else
		{
			Transaction.Cancel();
			CustomHLSLTools::ShowNotification(Error, false);
		}
		return FReply::Handled();
	}

	void RenameShaderFile(const TWeakObjectPtr<UObject>& Node, const FString& VirtualPath, const FString& NewName, const TWeakPtr<IPropertyUtilities>& PropertyUtilities)
	{
		if (!Node.IsValid())
		{
			return;
		}

		FText Error;
		FScopedTransaction Transaction(LOCTEXT("RenameShaderTransaction", "Rename Shader File"));
		if (!CustomHLSLNiagara::RenameShaderFile(Node.Get(), VirtualPath, NewName, Error))
		{
			Transaction.Cancel();
			CustomHLSLTools::ShowNotification(Error, false);
		}

		// Refresh in both cases so that a rejected name goes back to the current one.
		Refresh(PropertyUtilities);
	}

	FReply ConvertShaderFile(const TWeakObjectPtr<UObject>& Node, const FString& VirtualPath, bool bToInline, const TWeakPtr<IPropertyUtilities>& PropertyUtilities)
	{
		if (!Node.IsValid())
		{
			return FReply::Handled();
		}

		const FText Question = bToInline
			? LOCTEXT("ConvertToInlineQuestion", "Rewrite {0} as an inline file?\n\nThe function becomes the body of the node: arguments named after Niagara variables (Particles_Velocity) turn into the variables (Particles.Velocity) and a return value becomes the out argument Result. The file is rewritten.")
			: LOCTEXT("ConvertToFunctionQuestion", "Rewrite {0} as a function file?\n\nThe Niagara variables that the body uses become arguments named after them (Particles.Velocity becomes Particles_Velocity). The file is rewritten.");
		if (FMessageDialog::Open(EAppMsgType::YesNo, FText::Format(Question, FText::FromString(VirtualPath))) != EAppReturnType::Yes)
		{
			return FReply::Handled();
		}

		FText Error;
		FScopedTransaction Transaction(LOCTEXT("ConvertShaderTransaction", "Convert Shader File"));
		const bool bConverted = bToInline
			? CustomHLSLNiagara::ConvertToInline(Node.Get(), VirtualPath, Error)
			: CustomHLSLNiagara::ConvertToFunction(Node.Get(), VirtualPath, Error);
		if (bConverted)
		{
			CustomHLSLTools::ShowNotification(FText::Format(LOCTEXT("ShaderConverted", "Converted {0}."), FText::FromString(VirtualPath)), true);
		}
		else
		{
			Transaction.Cancel();
			CustomHLSLTools::ShowNotification(Error, false);
		}
		Refresh(PropertyUtilities);
		return FReply::Handled();
	}

	FReply SetUpFromIncludeFile(const TWeakObjectPtr<UObject>& Node, const FString& VirtualPath, const TWeakPtr<IPropertyUtilities>& PropertyUtilities)
	{
		if (!Node.IsValid())
		{
			return FReply::Handled();
		}

		FText Error;
		FScopedTransaction Transaction(LOCTEXT("SetupNodeTransaction", "Set Up Custom Hlsl Node from Shader File"));
		if (CustomHLSLNiagara::SetUpFromShaderFile(Node.Get(), VirtualPath, FString(), Error))
		{
			CustomHLSLTools::ShowNotification(LOCTEXT("NodeSetUp", "Set up the Custom Hlsl node from the function signature."), true);
			Refresh(PropertyUtilities);
		}
		else
		{
			Transaction.Cancel();
			CustomHLSLTools::ShowNotification(Error, false);
		}
		return FReply::Handled();
	}

	/** Adds a drop down listing the .ush files in <Project>/Shaders. Does nothing if there are none. */
	void AddExistingShaderRow(IDetailCategoryBuilder& Category, const TWeakObjectPtr<UObject>& Node, const FString& CurrentVirtualPath, const TWeakPtr<IPropertyUtilities>& PropertyUtilities)
	{
		const TArray<FString> Names = CustomHLSLTools::FindProjectShaderFiles(CustomHLSLTools::EShaderFileFilter::NiagaraOnly);
		if (Names.IsEmpty())
		{
			return;
		}

		FString CurrentName;
		if (!CurrentVirtualPath.IsEmpty())
		{
			CustomHLSLTools::GetProjectShaderRelativeName(CurrentVirtualPath, CurrentName);
		}

		// The type of each file, shown next to its name: a file with the inline marker is an inline file, any other is a function.
		const TSharedRef<TMap<FString, FText>> Labels = MakeShared<TMap<FString, FText>>();
		const TSharedRef<TArray<TSharedPtr<FString>>> Options = MakeShared<TArray<TSharedPtr<FString>>>();
		TSharedPtr<FString> Current;
		for (const FString& Name : Names)
		{
			FString Source;
			const FString File = CustomHLSLTools::GetAbsoluteShaderPath(FString::Printf(TEXT("/Project/%s.ush"), *Name));
			const bool bInline = !File.IsEmpty() && FFileHelper::LoadFileToString(Source, *File) && CustomHLSLTools::IsNiagaraInlineSource(Source);
			Labels->Add(Name, FText::Format(LOCTEXT("ExistingShaderOption", "{0}  [{1}]"), FText::FromString(Name), bInline ? LOCTEXT("TypeInline", "Inline") : LOCTEXT("TypeFunction", "Function")));

			Options->Add(MakeShared<FString>(Name));
			if (Name == CurrentName)
			{
				Current = Options->Last();
			}
		}

		Category.AddCustomRow(LOCTEXT("ExistingShaderRow", "Existing Shader File"))
		.NameContent()
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text(LOCTEXT("ExistingShaderLabel", "Existing Shader File"))
			.ToolTipText(LOCTEXT("ExistingShaderTooltip", "Uses a file that already exists in <Project>/Shaders. Sets the include file, the pins and the code from the signature of its function."))
		]
		.ValueContent()
		.MinDesiredWidth(250.0f)
		[
			SNew(SComboBox<TSharedPtr<FString>>)
			.OptionsSource(&Options.Get())
			.InitiallySelectedItem(Current)
			.OnGenerateWidget_Lambda([Labels](TSharedPtr<FString> Item)
			{
				return SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.Text(Labels->FindRef(*Item));
			})
			.OnSelectionChanged_Lambda([Options, Node, CurrentVirtualPath, CurrentName, PropertyUtilities](TSharedPtr<FString> Selected, ESelectInfo::Type SelectInfo)
			{
				if (!Selected.IsValid() || SelectInfo == ESelectInfo::Direct || !Node.IsValid() || *Selected == CurrentName)
				{
					return;
				}

				FText Error;
				const FString NewVirtualPath = FString::Printf(TEXT("/Project/%s.ush"), **Selected);
				FScopedTransaction Transaction(LOCTEXT("SelectShaderTransaction", "Use Existing Shader File"));
				if (CustomHLSLNiagara::SetUpFromShaderFile(Node.Get(), NewVirtualPath, CurrentVirtualPath, Error))
				{
					CustomHLSLTools::ShowNotification(FText::Format(LOCTEXT("ShaderSelected", "Set up the Custom Hlsl node from {0}."), FText::FromString(NewVirtualPath)), true);
				}
				else
				{
					Transaction.Cancel();
					CustomHLSLTools::ShowNotification(Error, false);
				}
				Refresh(PropertyUtilities);
			})
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(Current.IsValid() ? Labels->FindRef(*Current) : LOCTEXT("ExistingShaderHint", "Select a shader file..."))
			]
		];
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
	const TWeakPtr<IPropertyUtilities> PropertyUtilities = DetailBuilder.GetPropertyUtilities();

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

	// The shader file rows work on one node, and only for nodes whose code is a function body.
	const TWeakObjectPtr<UObject> Node = Nodes.Num() == 1 ? Nodes[0] : TWeakObjectPtr<UObject>();
	if (Node.IsValid() && CustomHLSLNiagara::SupportsShaderFiles(Node.Get()))
	{
		// The shader file of the node is the one its code was synced from, otherwise the first include.
		const TArray<FString> IncludePaths = CustomHLSLNiagara::GetVirtualIncludePaths(Node.Get());
		const FString SyncedPath = CustomHLSLNiagara::GetSyncedSourcePath(Node.Get());
		const FString VirtualPath = !SyncedPath.IsEmpty() ? SyncedPath : (IncludePaths.IsEmpty() ? FString() : IncludePaths[0]);

		if (VirtualPath.IsEmpty())
		{
			// Until a shader file is attached, only offer to create one.
			const TSharedRef<FString> NewShaderName = MakeShared<FString>();

			Category.AddCustomRow(LOCTEXT("CreateShaderRow", "Create Shader File"))
			.NameContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(LOCTEXT("CreateShaderLabel", "New Shader File"))
				.ToolTipText(LOCTEXT("CreateShaderLabelTooltip", "Creates <Project>/Shaders/<Name>.ush from this node's pins. Create Inline writes the body of the node, which is copied into the node whenever the file is saved. Create Function writes a plain HLSL function that the node includes and calls. Sub folders such as Sub/MyFunc are allowed."))
			]
			.ValueContent()
			.MinDesiredWidth(250.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SEditableTextBox)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.HintText(LOCTEXT("CreateShaderHint", "MyFunc"))
					.OnTextChanged_Lambda([NewShaderName](const FText& Text)
					{
						*NewShaderName = Text.ToString();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("CreateShaderButton", "Create Inline"))
					.ToolTipText(LOCTEXT("CreateShaderButtonTooltip", "Creates a shader file with an empty body, with the node's pins as arguments, and copies the body into this node whenever the file is saved. Niagara variables and data interface pins can be used in the body as they are. Existing files are never overwritten."))
					.OnClicked_Lambda([Node, NewShaderName, PropertyUtilities]()
					{
						return CreateShaderFile(Node, *NewShaderName, true, PropertyUtilities);
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("CreateFunctionButton", "Create Function"))
					.ToolTipText(LOCTEXT("CreateFunctionButtonTooltip", "Creates a shader file with a plain HLSL function built from this node's pins, and sets up this node to include and call it. Niagara variables cannot be used inside the function; name arguments after them (Particles_Velocity) to bind them. Existing files are never overwritten."))
					.OnClicked_Lambda([Node, NewShaderName, PropertyUtilities]()
					{
						return CreateShaderFile(Node, *NewShaderName, false, PropertyUtilities);
					})
				]
			];

			AddExistingShaderRow(Category, Node, FString(), PropertyUtilities);
			return;
		}

		FString RelativeName;
		const bool bIsProjectFile = CustomHLSLTools::GetProjectShaderRelativeName(VirtualPath, RelativeName);

		Category.AddCustomRow(LOCTEXT("ShaderFileRow", "Shader File"))
		.NameContent()
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text(LOCTEXT("ShaderFileLabel", "Shader File"))
			.ToolTipText(LOCTEXT("ShaderFileLabelTooltip", "Name of the file in <Project>/Shaders. Editing it renames the file and the function inside it, and updates Virtual Include File Paths and the code."))
		]
		.ValueContent()
		.MinDesiredWidth(250.0f)
		[
			SNew(SEditableTextBox)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text(FText::FromString(bIsProjectFile ? RelativeName : VirtualPath))
			.IsReadOnly(!bIsProjectFile)
			.OnTextCommitted_Lambda([Node, VirtualPath, RelativeName, PropertyUtilities, bRenamed = MakeShared<bool>(false)](const FText& Text, ETextCommit::Type)
			{
				// Enter and the loss of focus both commit the text; the file is renamed only once for this row.
				if (!*bRenamed && Text.ToString() != RelativeName)
				{
					*bRenamed = true;
					RenameShaderFile(Node, VirtualPath, Text.ToString(), PropertyUtilities);
				}
			})
		];

		const bool bIsInline = CustomHLSLNiagara::GetShaderFileType(Node.Get(), VirtualPath) == CustomHLSLNiagara::EShaderFileType::Inline;
		Category.AddCustomRow(LOCTEXT("ShaderTypeRow", "Shader File Type"))
		.NameContent()
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text(LOCTEXT("ShaderTypeLabel", "Type"))
			.ToolTipText(LOCTEXT("ShaderTypeLabelTooltip", "An inline file holds the body of the node, which is copied into it whenever the file is saved. A function file holds a plain HLSL function that the node includes and calls."))
		]
		.ValueContent()
		.MinDesiredWidth(250.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(bIsInline ? LOCTEXT("TypeInline", "Inline") : LOCTEXT("TypeFunction", "Function"))
				.ToolTipText(bIsInline
					? LOCTEXT("TypeInlineTooltip", "The body of this file is copied into the node whenever the file is saved. Niagara variables and data interface pins can be used in it as they are.")
					: LOCTEXT("TypeFunctionTooltip", "This file is a plain HLSL function that the node includes and calls. Name arguments after Niagara variables (Particles_Velocity) to bind them."))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.Text(bIsInline ? LOCTEXT("ConvertToFunction", "Convert to Function") : LOCTEXT("ConvertToInline", "Convert to Inline"))
				.ToolTipText(bIsInline
					? LOCTEXT("ConvertToFunctionTooltip", "Rewrites the file as a plain HLSL function that the node includes. The Niagara variables the body uses become arguments named after them.")
					: LOCTEXT("ConvertToInlineTooltip", "Rewrites the file as an inline file that is copied into the node. Arguments named after Niagara variables turn into the variables."))
				.OnClicked_Lambda([Node, VirtualPath, bIsInline, PropertyUtilities]()
				{
					return ConvertShaderFile(Node, VirtualPath, !bIsInline, PropertyUtilities);
				})
			]
		];

		AddExistingShaderRow(Category, Node, VirtualPath, PropertyUtilities);

		Category.AddCustomRow(LOCTEXT("SetupFromFileRow", "Set Up From Include File"))
		.WholeRowContent()
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(LOCTEXT("SetupFromFile", "Set Up Node from Shader File"))
			.ToolTipText(LOCTEXT("SetupFromFileTooltip", "Reads the shader file of this node again. An inline file is copied into the node, and its arguments become pins. For a function file, the pins and the code come from the signature: arguments named after a Niagara variable (Particles_Velocity, Engine_DeltaTime, ...) are bound to it, the others become pins."))
			.OnClicked_Lambda([Node, VirtualPath, PropertyUtilities]()
			{
				return SetUpFromIncludeFile(Node, VirtualPath, PropertyUtilities);
			})
		];
	}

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
