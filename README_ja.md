# Custom HLSL Tools

[English](README.md) | 日本語

マテリアルの **Custom ノード**で使う HLSL を、外部エディタ(VS Code / Rider / Visual Studio など)で編集するためのエディタ専用プラグインです。

![デモ](docs/demo.gif)

## 機能

- シェーダーファイルの新規作成
- シェーダーファイルを外部エディタで開く
- 既存シェーダーファイルの利用
- パラメータの自動セットアップ
- 保存時の自動再コンパイル
- Niagara の Custom HLSL ノードに対応

## 設定
`Editor Preferences > Plugins > Custom HLSL Tools` から設定を編集します。

## 使い方

1. `<Project>/Shaders/MyFunc.ush` を作成し、関数を定義します。
   ```hlsl
     float3 MyFunc(float3 A, float B)
     {
         return A * B;
     }
   ```
2. エディタを(再)起動します。`/Project` の仮想パスは、起動時に `<Project>/Shaders` が存在する場合のみ登録されます。
3. Custom ノードの `Include File Paths` に `/Project/MyFunc.ush` を追加し、`Code` に `return MyFunc(A, B);` と書きます。
4. Details の **Open Include Files in External Editor** を押して編集し、保存します。

## インストール

このリポジトリを `<Project>/Plugins/CustomHLSLTools` に配置します。

## 対応バージョン

UE 5.8

## ライセンス

本プラグインのコードは [MIT License](LICENSE) で提供されます。

Unreal Engine 本体は、Epic Games の [Unreal Engine EULA](https://www.unrealengine.com/eula) に従います。

## サポート

不具合報告・要望は [GitHub Issues](https://github.com/kugimasa/CustomHLSLTools/issues) へお願いします。