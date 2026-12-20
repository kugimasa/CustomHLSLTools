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
- Niagara の Custom HLSL ノード での利用

## 設定

`Editor Preferences > Plugins > Custom HLSL Tools` からプラグイン関連の設定が可能です。

## 使い方

- シェーダー名を決めて「Create」ボタンを押します。
- 「Open Include Files in External Editor」から外部エディタを開きます。
-  「Set Up Node from Include File」からシェーダーパラーメータのセットアップが可能です。 
-  既存のシェーダーを利用したい場合は「Existing Shader File」から選択可能です。

## インストール

このリポジトリを `<Project>/Plugins/CustomHLSLTools` に配置します。

[リリース](https://github.com/kugimasa/CustomHLSLTools/releases) からWin64版のビルド済みバイナリも取得可能です。

## 対応バージョン

UE 5.8 - 5.9

## ライセンス

本プラグインのコードは [MIT License](LICENSE) で提供されます。

Unreal Engine 本体は、Epic Games の [Unreal Engine EULA](https://www.unrealengine.com/eula) に従います。

## サポート

不具合報告・要望は [GitHub Issues](https://github.com/kugimasa/CustomHLSLTools/issues) へお願いします。