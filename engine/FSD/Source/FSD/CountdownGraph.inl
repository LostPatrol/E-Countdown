// UE4.27 K2 graph helpers for the E-Countdown Blueprints.

// Add a graph node and lay out the generated graph for inspection.
template<class T> T* Node(UEdGraph* Graph)
{
    auto* Result = NewObject<T>(Graph);
    Graph->AddNode(Result, false, false);
    Result->CreateNewGuid();
    Result->NodePosX = (Graph->Nodes.Num() % 5) * 370;
    Result->NodePosY = (Graph->Nodes.Num() / 5) * 210;
    return Result;
}

// Resolve the named port on the normal UE4.27 K2 schema.
UEdGraphPin* Pin(UEdGraphNode* Item, const TCHAR* Name)
{
    auto* Result = Item->FindPin(FName(Name));
    checkf(Result, TEXT("Missing %s on %s"), Name, *Item->GetName());
    return Result;
}

// Let K2 handle the ordinary type conversions and connections.
void Wire(UEdGraphPin* From, UEdGraphPin* To)
{
    checkf(GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(From, To),
        TEXT("Cannot connect %s.%s to %s.%s"), *From->GetOwningNode()->GetName(), *From->PinName.ToString(),
        *To->GetOwningNode()->GetName(), *To->PinName.ToString());
}

// Connect to a named pin on the next node.
void Wire(UEdGraphPin* From, UEdGraphNode* Item, const TCHAR* Name) { Wire(From, Pin(Item, Name)); }

// Build the pin type for a scalar or typed object reference.
FEdGraphPinType Type(FName Category, UClass* Class = nullptr)
{
    FEdGraphPinType Result;
    Result.PinCategory = Category;
    Result.PinSubCategoryObject = Class;
    return Result;
}

// Invoke the supplied engine or stock Blueprint function.
UK2Node_CallFunction* Call(UEdGraph* Graph, UClass* Class, const TCHAR* Name,
    UEdGraphPin* Exec = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Function = Class->FindFunctionByName(FName(Name));
    checkf(Function, TEXT("Missing %s.%s"), *Class->GetName(), Name);
    auto* Result = Node<UK2Node_CallFunction>(Graph);
    Result->SetFromFunction(Function);
    Result->AllocateDefaultPins();
    if (Exec) Wire(Exec, Result, TEXT("execute"));
    if (Target) Wire(Target, Result, TEXT("self"));
    return Result;
}

// Read a returned value or continue execution.
UEdGraphPin* Out(UEdGraphNode* Item) { return Pin(Item, TEXT("ReturnValue")); }
UEdGraphPin* Then(UEdGraphNode* Item) { return Pin(Item, TEXT("then")); }

// Read a member on the specified Blueprint class.
UEdGraphPin* Read(UEdGraph* Graph, UClass* Class, const TCHAR* Name, UEdGraphPin* Target = nullptr)
{
    auto* Result = Node<UK2Node_VariableGet>(Graph);
    if (Target) Result->VariableReference.SetExternalMember(FName(Name), Class);
    else Result->VariableReference.SetSelfMember(FName(Name));
    Result->AllocateDefaultPins();
    if (Target) Wire(Target, Result, TEXT("self"));
    return Pin(Result, Name);
}

// Convert an object to a specific stock or owned Blueprint class.
UEdGraphPin* CastTo(UEdGraph* Graph, UEdGraphPin* Object, UClass* Class)
{
    auto* Result = Node<UK2Node_DynamicCast>(Graph);
    Result->TargetType = Class;
    Result->SetPurity(true);
    Result->AllocateDefaultPins();
    Wire(Object, Result->GetCastSourcePin());
    return Result->GetCastResultPin();
}

// Prevent local UI work when a mission object or widget is unavailable.
UEdGraphPin* Valid(UEdGraph* Graph, UEdGraphPin* Object)
{
    auto* Result = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsValid"));
    Wire(Object, Result, TEXT("Object"));
    return Out(Result);
}

// Branch without introducing any side effects of its own.
UK2Node_IfThenElse* Branch(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Condition)
{
    auto* Result = Node<UK2Node_IfThenElse>(Graph);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("execute"));
    Wire(Condition, Result, TEXT("Condition"));
    return Result;
}

// Create a binary Kismet math expression with an optional literal input.
UEdGraphPin* Math(UEdGraph* Graph, const TCHAR* Name, UEdGraphPin* A,
    UEdGraphPin* B = nullptr, const TCHAR* LiteralB = nullptr)
{
    auto* Result = Call(Graph, UKismetMathLibrary::StaticClass(), Name);
    if (A) Wire(A, Result, TEXT("A"));
    if (B) Wire(B, Result, TEXT("B"));
    if (LiteralB) Pin(Result, TEXT("B"))->DefaultValue = LiteralB;
    return Out(Result);
}

// Locate a function graph's entry after adding it to a Blueprint.
UK2Node_FunctionEntry* Function(UBlueprint* Blueprint, const TCHAR* Name)
{
    auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
    FBlueprintEditorUtils::AddFunctionGraph(Blueprint, Graph, true, static_cast<UClass*>(nullptr));
    TArray<UK2Node_FunctionEntry*> Entries;
    Graph->GetNodesOfClass(Entries);
    check(Entries.Num() == 1);
    return Entries[0];
}

// Iterate through local widgets with the standard Blueprint macro.
UK2Node_MacroInstance* ForEach(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Items)
{
    auto* Standard = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    check(Standard);
    auto** Macro = Standard->MacroGraphs.FindByPredicate([](const UEdGraph* Candidate) {
        return Candidate && Candidate->GetFName() == TEXT("ForEachLoop");
    });
    check(Macro);
    auto* Result = Node<UK2Node_MacroInstance>(Graph);
    Result->SetMacroGraph(*Macro);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("Exec"));
    Wire(Items, Result, TEXT("Array"));
    return Result;
}
