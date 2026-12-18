# Custom HLSL Tools

[English](README.md) | 日本語

マテリアルの **Custom ノード**で使う HLSL を、外部エディタ(VS Code / Rider / Visual Studio など)で編集するためのエディタ専用プラグインです。

![デモ](docs/demo.gif)

## 機能

- **Open Include Files in External Editor** ボタン
Custom ノードの Details に追加されます。`Include File Paths` に登録された `.ush` / `.usf` を外部エディタで開きます。
- **シェーダーファイルの新規作成** (Custom ノードの Details パネル)
  `MyFunc` のような名前 (`Sub/MyFunc` のようにサブフォルダも可) を入力して **Create** を押すと、ノードの入力と出力タイプから関数を生成した `<Project>/Shaders/MyFunc.ush` を作成し、ノードの `Include File Paths` / `Code` / `Description` をそれを呼ぶ形に設定します。`Code` に記述済みの HLSL は関数の中身として引き継ぎます (`Code` が空の場合は雛形を生成します)。引数の型は接続されている値の型になり、`Parameters`・テクスチャのサンプラー・`Additional Outputs` は必要に応じて引数として渡します。既存ファイルは上書きしません。`<Project>/Shaders` が無い場合は作成し、エディタ再起動なしで `/Project` にマップします。
  シェーダーファイルが未設定の間は **Create** だけが表示されます。作成後は **Shader File** 欄でファイル名を変更でき、ファイル・ファイル内の関数名・`Include File Paths` / `Code` / `Description` がまとめて更新されます。
- **既存シェーダーファイルの利用**
  **Existing Shader File** のプルダウンに `<Project>/Shaders` の `.ush` を一覧表示します (ファイルがある場合のみ表示)。選ぶと関数シグネチャからノードを設定し、既にファイルが設定されているノードでは現在の `Include File Paths` のエントリを置き換えます。
- **Set Up Node from Include File** ボタン
  `Include File Paths` の先頭ファイルの関数シグネチャを読み取り、`Inputs` / `Output Type` / `Code` を設定します。名前が変わらない入力は接続を維持します。戻り値は `float` / `float2` / `float3` / `float4` / `FMaterialAttributes` に対応 (`out` / `inout` 引数は `Additional Outputs` と同名のもののみ対応)。`Parameters` とテクスチャのサンプラー引数は、入力ピンにせずそのまま渡します。
- **保存時の自動再コンパイル**
`<Project>/Shaders` と(エンジン以外の)有効なプラグインの `Shaders` フォルダを監視し、`.ush` / `.usf` が保存されると、そのフォルダのファイルを include しているロード済みマテリアルを再コンパイルします。
- **Niagara の Custom Hlsl ノード** (Niagara プラグインが有効な場合)
  Niagara の Custom Hlsl ノードの Details にも、同じ機能が加わります: **Open Include Files in External Editor**、**Create Inline**、**Create Function**、**Shader File** 欄 (名前変更)、**Existing Shader File** のプルダウン、**Set Up Node from Shader File**。対象は、コードが関数本体のノードで、動的入力 (式) には使えません。`.ush` を保存すると、それを使っているノードを更新し、影響を受ける Niagara システムの再コンパイルを要求します。CPU・GPU のどちらのシミュレーションでも動きます。シェーダーファイルには、2 つのタイプがあります。シェーダーファイル名の下の **Type** の行に、ノードが使っているタイプが表示され、**Convert to Inline** / **Convert to Function** で、もう一方のタイプにファイルを書き換えられます (関数が 1 つだけのファイルが対象です):
  - **インラインのファイル** (**Create Inline**): ファイルが、ノードの本体を、Niagara の書き方のまま持つので、Niagara の変数 (`Particles.Velocity`、`Engine.DeltaTime`、`Module.X` など) と、データインターフェースのピンを、そのまま使えます。1 行目に `// CustomHLSLTools: Niagara inline` というコメントを書きます。関数の引数がノードのピンになり (`in` は入力、`out` は出力。対応する型は `float`、`float2`、`float3`、`float4`、`int`、`bool`)、本体は、ファイルを保存するたびにノードへコピーされます。本体が Niagara の変数を使う場合は、Parameter Map の入力と出力が追加されます。ファイルから作ったピンは、引数を消すと消えます。データインターフェースのピンなど、手で足したピンは、そのまま残ります。コンパイルエラーは、ファイル名とファイル内の行 (`/Project/MyNode.ush:7`) で表示されます。
    ```hlsl
    // CustomHLSLTools: Niagara inline
    void Swirl(float Strength, out float Speed)
    {
        Particles.Velocity += cross(float3(0, 0, 1), Particles.Position) * Strength * Engine.DeltaTime;
        Speed = length(Particles.Velocity);
    }
    ```
    `Module.X` は、先に、モジュール側で宣言しておく必要があります (例: Map Get ノード)。Niagara は、Custom Hlsl ノードのコードから、モジュール入力を作りません。
    データインターフェース: ピンは、手でノードに足して名前を付け、接続します (例: Map Get ノード)。未接続のデータインターフェースのピンは、`Incorrect number of outputs` でコンパイルに失敗します。CPU では、`SampleCurve` などのデータインターフェースの関数の引数を、リテラルにする必要があります (`Curve.SampleCurve(0.5, Value)`)。入力ピンの変数を渡すと、`out/inout parameters must be lvalues` になります。GPU では、どちらも通ります。これらは、このプラグインではなく、Niagara 側の制約です。
  - **関数のファイル** (**Create Function**): ノードが `Virtual Include File Paths` で include して呼ぶ、通常の HLSL 関数です。Niagara が翻訳するのは、ノード自身のコードだけなので、関数の中には、Niagara の変数を書けません。代わりに、引数を、変数名のドットをアンダースコアにした名前にすると、ノードの設定時にバインドされます (`Particles_Velocity` は `Particles.Velocity`、`Engine_DeltaTime` は `Engine.DeltaTime`。`__` は変数名の中のアンダースコア 1 つを表します)。バインドできる名前空間は `Particles`、`Emitter`、`System`、`Engine`、`Module`、`User`、`Transient`、`Local` です。それ以外の引数はピンになり、戻り値は出力 `Result` になります。
    ```hlsl
    void Swirl(float3 Particles_Position, inout float3 Particles_Velocity, float Engine_DeltaTime, float Strength)
    {
        Particles_Velocity += cross(float3(0, 0, 1), Particles_Position) * Strength * Engine_DeltaTime;
    }
    ```
- **設定** (`Editor Preferences > Plugins > Custom HLSL Tools`)
外部エディタの起動方法 (Source Code Accessor / OS 関連付け / 任意コマンド)、自動再コンパイルの ON/OFF、待ち時間。
`Source Code Accessor` を選んだ場合は `Editor Preferences > General > Source Code` で選択したエディタが使われます。VS Code で、プロジェクトの `.code-workspace` が存在しない場合は、空のワークスペース文書が作られないよう、ファイルだけを開きます (カスタムコマンドが設定されていればそれで、なければ OS の関連付けで開きます)。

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

## 仕組み・制約

- include ファイルの内容ハッシュはマテリアルのシェーダーマップ ID に含まれるため、`FlushShaderFileCache()` 後に再コンパイルすれば変更が反映されます。
- 仮想パスの解決は `GetShaderSourceFilePath()` を使っており、拡張子は `.ush` / `.usf` のみ有効です。
- 再コンパイル対象の判定は「変更があった監視フォルダ配下のファイルを include しているか」です。`.ush` 内からさらに include されるファイルの変更も拾えますが、同じフォルダの別ファイルの変更でも再コンパイルされることがあります。
- マテリアルインスタンスは親マテリアルが再コンパイルされると更新されます。

## 対応バージョン

UE 5.8

## ライセンス

本プラグインのコードは [MIT License](LICENSE) で提供されます。

Unreal Engine 本体は、Epic Games の [Unreal Engine EULA](https://www.unrealengine.com/eula) に従います。

## サポート

不具合報告・要望は [GitHub Issues](https://github.com/kugimasa/CustomHLSLTools/issues) へお願いします。