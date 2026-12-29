using ReeLib.Efx;
using ReeLib;
using System.Collections;
using System.Reflection;
using System.Text.Json;
static object? Tree(object? o,int d=0) {
 if(o==null||d>12)return null;
 var t=o.GetType();
 if(t.IsEnum)return o.ToString();
 if(t.IsPrimitive||o is string||o is Guid)return o;
 if(o is byte[] bytes)return Convert.ToBase64String(bytes);
 if(o is IEnumerable list)return list.Cast<object?>().Select(x=>Tree(x,d+1)).ToList();
 var result=new Dictionary<string,object?>();
 foreach(var f in t.GetFields(BindingFlags.Instance|BindingFlags.Public)){
  if(f.Name is "Version" or "handler" or "parentFile")continue;
  var v=f.GetValue(o);if(v!=null)result[f.Name]=Tree(v,d+1);
 }
 if(result.Count==0&&t.IsValueType)return o.ToString();
 return result;
}
var options=new JsonSerializerOptions{NumberHandling=System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals};
var entries=new Dictionary<string,byte[]>();
using var output=new StreamWriter(File.Open(Path.Join(args[1],"attributes.jsonl"),FileMode.CreateNew));
foreach(var line in File.ReadLines(Path.Join(args[1],"efxrows.tsv"))){
 var c=line.Split('\t');
 var key=c[0];int type=int.Parse(c[5]),size=int.Parse(c[6]),pos=int.Parse(c[7]),seq=int.Parse(c[8]);
 if(!entries.ContainsKey(key))entries[key]=File.ReadAllBytes(Path.Join(args[0],key));
 var typeName="unknown";
 var ok=false;
 object? obj=null;
 const EfxVersion v=EfxVersion.MHWilds;
 var t=v.GetAttributeType(type);
 typeName=t.ToString();
 // PlayEmitter is expanded recursively by the manifest. The sole collision
 // influence record belongs to the shell's physics, not the visual material.
 // VanishArea3D on the original 000 VNS_smk has 12 more bytes
 // than this decoder knows. Retain the raw span, not partial data.
 if(type!=158 && type!=171 && !(type==92 && size==66)){
  using var handler=new FileHandler(new MemoryStream(entries[key],pos,size,false),key);
  var attr=EFXAttribute.Create(v,t,seq);attr.Version=v;
  attr.Read(handler);
  ok=handler.Position==size;
  if(!ok) throw new InvalidDataException($"{key} +{pos} {typeName}: {handler.Position} != {size}");
  obj=Tree(attr);
 }
 output.WriteLine(JsonSerializer.Serialize(new{key,pos,ok,typeName,obj},options));
}
